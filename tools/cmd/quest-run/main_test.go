package main

import (
	"bytes"
	"context"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/signal"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

const (
	shortTimeoutS     = "2"
	interruptTimeoutS = "60"            // long enough that only the interrupt ends the launch
	minForceStops     = 2               // one before the start, one after the interrupt
	waitBudget        = 5 * time.Second // a wait that is not met fails the test with what it waited for, inside the package timeout
	lobbyLine         = "1700000000.100 I/EVR: [NETGAME] NetGame switching state (from logged in, to lobby)"
	blockedLine       = "1700000000.100 I/ActivityLaunchInterceptorController: RequiresControllersLaunchInterceptor: com.readyatdawn.r15/com.oculus.gles3jni.MainActivity"
	dialogLine        = "1700000000.100 I/ActivityTaskManager: Launch is blocked because: a Reprojected OS dialog is currently showing"
	fakeSerial        = "FAKE0001"
	lsAnswer          = "nevr-2026-11-26T01-02-03.100.jsonl\nnevr-2026-11-26T09-10-11.200.jsonl\n"
)

func TestMain(m *testing.M) { testkit.Main(m, testkit.Fakes{"adb": fakeAdbMain}) }

// fakeAdbMain plays adb (ADR 0044 rule 10: the fake is Go, the test binary itself under the name adb). The files the test left
// in the fake's directory say what it answers: it answers `devices` and `shell ls`, streams logcat.txt for `logcat -v epoch` and
// then waits to be killed, as a real logcat does, and answers the other calls the tool makes. testkit records each call.
func fakeAdbMain(c *testkit.Call) int {
	joined := strings.Join(c.Args, " ")
	say := func(name string) {
		b, _ := os.ReadFile(filepath.Join(c.FakeDir, name))
		c.Stdout.Write(b)
	}
	switch {
	case strings.Contains(joined, "devices"):
		say("devices.txt")
	case strings.Contains(joined, "logcat -v epoch"):
		say("logcat.txt")
		stop := make(chan os.Signal, 1)
		signal.Notify(stop, syscall.SIGTERM, syscall.SIGINT)
		<-stop
	case strings.Contains(joined, "logcat -d"):
		fmt.Fprintln(c.Stdout, "final logcat")
	case strings.Contains(joined, "screencap"):
		fmt.Fprint(c.Stdout, "PNGDATA")
	case strings.Contains(joined, "dumpsys window"):
		fmt.Fprintln(c.Stdout, "mCurrentFocus=Window{dialog}")
	case strings.Contains(joined, "shell ls"):
		say("ls.txt")
	case strings.Contains(joined, "pull "):
		_ = os.WriteFile(c.Args[len(c.Args)-1], []byte("{\"pulled\":true}\n"), filePerm)
	case strings.Contains(joined, "am start"):
		fmt.Fprintln(c.Stdout, "Starting: Intent")
	}
	return 0
}

// fakeAdb is the fake adb of one test.
type fakeAdb struct {
	cmd *testkit.FakeCommand
	bin string
}

func newFakeAdb(t *testing.T, logcatLines []string, devices string) *fakeAdb {
	t.Helper()
	cmd := testkit.Fake(t, "adb")
	write(t, filepath.Join(cmd.Dir(), "logcat.txt"), strings.Join(logcatLines, "\n")+"\n")
	write(t, filepath.Join(cmd.Dir(), "devices.txt"), devices)
	write(t, filepath.Join(cmd.Dir(), "ls.txt"), lsAnswer)
	return &fakeAdb{cmd: cmd, bin: filepath.Join(cmd.Dir(), "adb")}
}

func write(t *testing.T, path, text string) {
	t.Helper()
	if err := os.WriteFile(path, []byte(text), filePerm); err != nil {
		t.Fatal(err)
	}
}

// calls is every adb call so far, its arguments joined by spaces.
func (f *fakeAdb) calls(t *testing.T) []string {
	t.Helper()
	var out []string
	for _, r := range f.cmd.Calls(t) {
		out = append(out, strings.Join(r.Args, " "))
	}
	return out
}

func (f *fakeAdb) called(t *testing.T, sub string) bool {
	t.Helper()
	for _, c := range f.calls(t) {
		if strings.Contains(c, sub) {
			return true
		}
	}
	return false
}

func readyDevice() string { return "List of devices attached\n" + fakeSerial + "\tdevice\n" }

// runCmd runs the command in process with the fake adb, output and work root in temp dirs.
func runCmd(t *testing.T, f *fakeAdb, out string, args ...string) (int, string, string) {
	t.Helper()
	var so, se bytes.Buffer
	env := map[string]string{"USER": "test", "NEVR_RUNTIME_WORK_ROOT": t.TempDir(), "XDG_STATE_HOME": t.TempDir(), "HOME": t.TempDir()}
	getenv := func(k string) string { return env[k] }
	full := append([]string{}, args...)
	full = append(full, "--adb", f.bin, "--out", out)
	code := run(full, getenv, &so, &se)
	return code, so.String(), se.String()
}

func TestLaunchReachesLobbyAndLeavesTheGameRunning(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{"noise", lobbyLine}, readyDevice())
	out := t.TempDir()
	code, stdout, stderr := runCmd(t, f, out, "launch", "--args", "-gametype echo_combat_private -mp", "--timeout", shortTimeoutS)
	if code != exitDone {
		t.Fatalf("exit %d, stderr: %s", code, stderr)
	}
	if !f.called(t, "am broadcast -a com.oculus.vrpowermanager.prox_close") {
		t.Error("the proximity override was not sent")
	}
	if !f.called(t, "am start -n com.readyatdawn.r15/com.oculus.gles3jni.MainActivity -e args '-gametype echo_combat_private -mp'") {
		t.Errorf("the game was not started with its command line in the args extra: %v", f.calls(t))
	}
	if f.called(t, "automation_disable") {
		t.Error("the sensor was given back although the run reached the lobby and the game is still running")
	}
	runDir := strings.TrimSpace(stdout)
	if _, err := os.Stat(filepath.Join(runDir, logcatName)); err != nil {
		t.Errorf("no logcat saved in %s: %v", runDir, err)
	}
	if _, err := os.Stat(filepath.Join(out, stateName)); err != nil {
		t.Errorf("no current.json for pull and stop: %v", err)
	}
}

// runDirOf is the run folder of the launch that ran under out (a blocked launch prints no path).
func runDirOf(t *testing.T, out string) string {
	t.Helper()
	entries, err := os.ReadDir(out)
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range entries {
		if e.IsDir() && strings.HasSuffix(e.Name(), "-launch") {
			return filepath.Join(out, e.Name())
		}
	}
	t.Fatalf("no launch run folder under %s", out)
	return ""
}

// indexOfCall is the position in the adb call log of the first call that contains sub, or -1.
func indexOfCall(calls []string, sub string) int {
	for i, c := range calls {
		if strings.Contains(c, sub) {
			return i
		}
	}
	return -1
}

func TestLaunchOrderIsOverrideThenStopThenClearThenStartAndTheDefaultCommandLineIsMp(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{lobbyLine}, readyDevice())
	if code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--timeout", shortTimeoutS); code != exitDone {
		t.Fatalf("exit %d: %s", code, stderr)
	}
	calls := f.calls(t)
	prox, stop, clearLog, start := indexOfCall(calls, "prox_close"), indexOfCall(calls, "force-stop"), indexOfCall(calls, "logcat -c"), indexOfCall(calls, "am start")
	if prox < 0 || stop < 0 || clearLog < 0 || start < 0 || !(prox < stop && stop < clearLog && clearLog < start) {
		t.Errorf("the launch is not override, force-stop, logcat clear, start in that order: %v", calls)
	}
	if !f.called(t, "-e args '-mp'") {
		t.Errorf("the default command line is not -mp: %v", calls)
	}
}

func TestLaunchBlockedByControllerCheckStopsAndRestores(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{blockedLine}, readyDevice())
	out := t.TempDir()
	code, _, stderr := runCmd(t, f, out, "launch", "--timeout", shortTimeoutS)
	if code != exitBlocked {
		t.Fatalf("exit %d, want %d; stderr: %s", code, exitBlocked, stderr)
	}
	if !strings.Contains(stderr, "blocked_controllers") {
		t.Errorf("the reason is not named: %s", stderr)
	}
	if _, err := os.Stat(filepath.Join(runDirOf(t, out), windowName)); err != nil {
		t.Errorf("the window state was not saved as %s: %v", windowName, err)
	}
	if !f.called(t, "screencap -p") || !f.called(t, "dumpsys window") {
		t.Errorf("the screen and the window state were not saved: %v", f.calls(t))
	}
	if !f.called(t, "automation_disable") || !f.called(t, "force-stop com.readyatdawn.r15") {
		t.Errorf("the headset was not put back: %v", f.calls(t))
	}
	if _, err := os.Stat(filepath.Join(out, stateName)); err == nil {
		t.Error("current.json exists after a blocked launch")
	}
}

func TestLaunchBlockedByDialogNamesTheReason(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{dialogLine}, readyDevice())
	code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--timeout", shortTimeoutS)
	if code != exitBlocked || !strings.Contains(stderr, "a Reprojected OS dialog is currently showing") {
		t.Fatalf("exit %d, stderr: %s", code, stderr)
	}
}

func TestLaunchTimeoutRestoresAndSavesEvidence(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{"noise only"}, readyDevice())
	code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--timeout", "1")
	if code != exitTimeout {
		t.Fatalf("exit %d, want %d; stderr: %s", code, exitTimeout, stderr)
	}
	if !f.called(t, "automation_disable") || !f.called(t, "screencap -p") {
		t.Errorf("no restore or no evidence after the timeout: %v", f.calls(t))
	}
}

func TestLaunchWithoutAHeadsetIsAUsageFailure(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, nil, "List of devices attached\n\n")
	code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--timeout", shortTimeoutS)
	if code != exitUsage || !strings.Contains(stderr, "no usable headset") {
		t.Fatalf("exit %d, stderr: %s", code, stderr)
	}
	if f.called(t, "prox_close") {
		t.Error("the headset was touched although none was ready")
	}
}

func TestLaunchInstallsTheApkFirst(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{lobbyLine}, readyDevice())
	code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--apk", "/x/test.apk", "--timeout", shortTimeoutS)
	if code != exitDone || !f.called(t, "install -r /x/test.apk") {
		t.Fatalf("exit %d, stderr %s, calls %v", code, stderr, f.calls(t))
	}
}

func TestStopGivesTheSensorBackAndClearsTheState(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{lobbyLine}, readyDevice())
	out := t.TempDir()
	if code, _, stderr := runCmd(t, f, out, "launch", "--timeout", shortTimeoutS); code != exitDone {
		t.Fatalf("launch exit %d: %s", code, stderr)
	}
	code, _, stderr := runCmd(t, f, out, "stop")
	if code != exitDone {
		t.Fatalf("stop exit %d: %s", code, stderr)
	}
	if !f.called(t, "force-stop") || !f.called(t, "automation_disable") {
		t.Errorf("stop did not stop the game and restore the sensor: %v", f.calls(t))
	}
	if _, err := os.Stat(filepath.Join(out, stateName)); err == nil {
		t.Error("current.json is still there after stop")
	}
}

func TestPullSavesTheNewestRunLogAndTheLogcat(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{lobbyLine}, readyDevice())
	out := t.TempDir()
	_, stdout, _ := runCmd(t, f, out, "launch", "--timeout", shortTimeoutS)
	runDir := strings.TrimSpace(stdout)
	code, pulled, stderr := runCmd(t, f, out, "pull")
	if code != exitDone {
		t.Fatalf("pull exit %d: %s", code, stderr)
	}
	if !f.called(t, "pull /sdcard/Android/media/com.readyatdawn.r15/files/nevr/logs/nevr-2026-11-26T09-10-11.200.jsonl "+filepath.Join(runDir, runLogName)) {
		t.Errorf("the newest run log was not pulled: %v", f.calls(t))
	}
	pulls := 0
	for _, c := range f.calls(t) {
		if strings.HasPrefix(c, "-s "+fakeSerial+" pull ") || strings.HasPrefix(c, "pull ") {
			pulls++
		}
	}
	if pulls != 1 {
		t.Errorf("the run log was pulled %d times, want once from the first folder that has one: %v", pulls, f.calls(t))
	}
	if !strings.Contains(pulled, runLogName) || !strings.Contains(pulled, "logcat-final.txt") {
		t.Errorf("the saved paths are not printed: %q", pulled)
	}
	if b, err := os.ReadFile(filepath.Join(runDir, runLogName)); err != nil || !strings.Contains(string(b), "pulled") {
		t.Errorf("the run log was not saved: %v", err)
	}
}

func TestPullWithoutARunIsAUsageFailure(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, nil, readyDevice())
	code, _, stderr := runCmd(t, f, t.TempDir(), "pull")
	if code != exitUsage || !strings.Contains(stderr, "no current run") {
		t.Fatalf("exit %d: %s", code, stderr)
	}
}

func TestProbeChangesNothingOnTheHeadset(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, nil, readyDevice())
	code, stdout, stderr := runCmd(t, f, t.TempDir(), "probe")
	if code != exitDone {
		t.Fatalf("probe exit %d: %s", code, stderr)
	}
	for _, forbidden := range []string{"prox_close", "automation_disable", "force-stop", "am start", "install", "SET_PROPERTY", "keyevent"} {
		if f.called(t, forbidden) {
			t.Errorf("probe sent %q", forbidden)
		}
	}
	probeDir := strings.TrimSpace(stdout[strings.LastIndex(strings.TrimSpace(stdout), "\n")+1:])
	for _, name := range []string{"dumpsys-power.txt", "dumpsys-input.txt", windowName, "packages.txt", "package-r15.txt", screenName} {
		if _, err := os.Stat(filepath.Join(probeDir, name)); err != nil {
			t.Errorf("probe did not save %s: %v", name, err)
		}
	}
	if !strings.Contains(stdout, "ro.product.model=") {
		t.Errorf("no facts printed: %q", stdout)
	}
}

func TestUnknownCommandIsAUsageFailure(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, nil, readyDevice())
	if code, _, _ := runCmd(t, f, t.TempDir(), "frobnicate"); code != exitUsage {
		t.Fatalf("exit %d", code)
	}
	if code, _, _ := runCmd(t, f, t.TempDir()); code != exitUsage {
		t.Fatalf("no command: exit %d", code)
	}
}

func TestPullAndStopFollowTheSerialTheLaunchRecorded(t *testing.T) {
	t.Parallel()
	const second = "FAKE0002"
	f := newFakeAdb(t, []string{lobbyLine}, "List of devices attached\n"+fakeSerial+"\tdevice\n"+second+"\tdevice\n")
	out := t.TempDir()
	if code, _, stderr := runCmd(t, f, out, "launch", "--serial", second, "--timeout", shortTimeoutS); code != exitDone {
		t.Fatalf("launch exit %d: %s", code, stderr)
	}
	// Two headsets are attached and no --serial is given: pull and stop use the one the launch recorded.
	if code, _, stderr := runCmd(t, f, out, "pull"); code != exitDone {
		t.Fatalf("pull exit %d: %s", code, stderr)
	}
	if !f.called(t, "-s "+second+" pull ") || f.called(t, "-s "+fakeSerial+" pull ") {
		t.Errorf("pull did not follow the recorded serial: %v", f.calls(t))
	}
	if code, _, stderr := runCmd(t, f, out, "stop"); code != exitDone {
		t.Fatalf("stop exit %d: %s", code, stderr)
	}
	if !f.called(t, "-s "+second+" shell am broadcast -a com.oculus.vrpowermanager.automation_disable") {
		t.Errorf("stop did not give the sensor back on the recorded serial: %v", f.calls(t))
	}
}

func TestABlockedLineOfAnotherAppDoesNotBlock(t *testing.T) {
	t.Parallel()
	other := "1700000000.100 I/ActivityLaunchInterceptorController: RequiresControllersLaunchInterceptor: com.example.other/.Main"
	f := newFakeAdb(t, []string{other, lobbyLine}, readyDevice())
	if code, _, stderr := runCmd(t, f, t.TempDir(), "launch", "--timeout", shortTimeoutS); code != exitDone {
		t.Fatalf("another app's blocked line stopped the run: exit %d, %s", code, stderr)
	}
}

// An interrupt during a launch (CTRL+C cancels the context) still stops the game and gives the sensor back: the restore must
// not run on the cancelled context.
func TestAnInterruptDuringALaunchStopsTheGameAndGivesTheSensorBack(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, []string{"noise only"}, readyDevice())
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	done := make(chan int, 1)
	var stdout, stderr bytes.Buffer
	args := []string{"launch", "--adb", f.bin, "--out", t.TempDir(), "--timeout", interruptTimeoutS}
	getenv := func(string) string { return "" }
	go func() {
		done <- command(ctx, args, getenv, &stdout, &stderr, slog.New(slog.NewJSONHandler(io.Discard, nil)))
	}()
	testkit.WaitFor(within(t), "the game was started", func() bool { return f.called(t, "am start") })
	cancel()
	var code int
	testkit.WaitFor(within(t), "the launch returned", func() bool {
		select {
		case code = <-done:
			return true
		default:
			return false
		}
	})
	// The interrupt may land while `am start` runs or while the logcat stream is read: either way the launch fails and restores.
	if code != exitFailed {
		t.Errorf("exit %d, stderr %q: want %d", code, stderr.String(), exitFailed)
	}
	if !f.called(t, "automation_disable") {
		t.Errorf("the sensor override was left on after an interrupt: %v", f.calls(t))
	}
	stops := 0
	for _, c := range f.calls(t) {
		if strings.Contains(c, "force-stop com.readyatdawn.r15") {
			stops++
		}
	}
	if stops < minForceStops {
		t.Errorf("the game was not stopped after the interrupt (%d force-stops): %v", stops, f.calls(t))
	}
}

func TestTheOutputFolderGetsAReadmeNamingWhoRanTheTool(t *testing.T) {
	t.Parallel()
	f := newFakeAdb(t, nil, readyDevice())
	out := t.TempDir()
	if code, _, stderr := runCmd(t, f, out, "probe"); code != exitDone {
		t.Fatalf("probe exit %d: %s", code, stderr)
	}
	b, err := os.ReadFile(filepath.Join(out, "README.md"))
	if err != nil || !strings.Contains(string(b), "Whose: test\n") || !strings.Contains(string(b), "Removed: ") {
		t.Errorf("README.md = %q, %v: want it to name the user from the environment (runCmd sets USER=test)", b, err)
	}
}

// within is t with the wait budget of these tests (testkit.WaitFor fails the test, naming what it waited for, when it runs out).
func within(t *testing.T) testkit.T { return testkit.Within(t, waitBudget) }

// The exit codes are the tool's interface (docs/reference/quest-unattended-run.md): a script reads them.
const (
	documentedDone    = 0
	documentedFailed  = 1
	documentedUsage   = 2
	documentedBlocked = 3
	documentedTimeout = 4
)

func TestExitCodesAreTheDocumentedOnes(t *testing.T) {
	t.Parallel()
	for _, c := range []struct {
		name      string
		got, want int
	}{
		{"done", exitDone, documentedDone}, {"failed", exitFailed, documentedFailed}, {"usage", exitUsage, documentedUsage},
		{"blocked", exitBlocked, documentedBlocked}, {"timeout", exitTimeout, documentedTimeout},
	} {
		if c.got != c.want {
			t.Errorf("exit code %s is %d, the documentation says %d", c.name, c.got, c.want)
		}
	}
}

// recipeCommand is the first command line below the just recipe whose header is header.
func recipeCommand(t *testing.T, justfile, header string) string {
	t.Helper()
	lines := strings.Split(justfile, "\n")
	for i, l := range lines {
		if l != header {
			continue
		}
		for _, body := range lines[i+1:] {
			if strings.TrimSpace(body) != "" {
				return strings.TrimSpace(body)
			}
		}
	}
	t.Fatalf("the justfile has no recipe %q", header)
	return ""
}

func TestJustRecipesForwardToTheTool(t *testing.T) {
	t.Parallel()
	text, err := os.ReadFile(filepath.Join("..", "..", "..", "justfile"))
	if err != nil {
		t.Fatal(err)
	}
	for header, want := range map[string]string{
		"quest-run *args: go-tools": `build/go-tools/quest-run launch "$@"`,
		"quest-log *args: go-tools": `build/go-tools/quest-run pull "$@"`,
	} {
		if got := recipeCommand(t, string(text), header); got != want {
			t.Errorf("recipe %q runs %q, want %q", header, got, want)
		}
	}
}

func TestALogcatThatEndsUnderACancelledContextIsAnInterrupt(t *testing.T) {
	t.Parallel()
	live, cancel := context.WithCancel(context.Background())
	if got := logcatEnded(live); got != "logcat ended before the lobby" {
		t.Errorf("under a live context: %q", got)
	}
	cancel()
	if got := logcatEnded(live); got != "interrupted" {
		t.Errorf("under a cancelled context: %q", got)
	}
}
