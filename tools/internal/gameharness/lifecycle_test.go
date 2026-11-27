package gameharness

import (
	"crypto/sha256"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"testing"
	"time"
)

// Counts and sizes a test names.
const (
	installFileBytes = 100
	spaceSlack       = 1
	fixtureUID       = 4242
	runCopyFailed    = 1
	launcherFailed   = 3
	stepCount        = 10
	signalledExit    = -1
	plentyOfSpace    = 1 << 40
	scopeFlagCount   = 3
	copyStep         = 1
	prefixStep       = 2
	signInOutStep    = 8
	signInStep       = 3
	scopeStep        = 4
	stopStep         = 6
)

// Modes of the files a test makes.
const (
	testDirMode  = 0o755
	testFileMode = 0o644
	testExeMode  = 0o755
	readableMode = 0o644
	// groupSharedMode is the owner's secrets file: its group reads and writes it.
	groupSharedMode = 0o660
	unreadableMode  = 0o200
)

// fakeRunner is a Runner that starts nothing: it records each command, answers by name, and lets a handler stand in for the
// game's effects. A started process is a fakeProc; the launcher's is launcherProc when a test sets one.
type fakeRunner struct {
	t              *testing.T
	cmds           []Cmd
	started        []Cmd
	procs          []*fakeProc
	pgrepExit      int
	wineserverExit int
	winebootExit   int
	wineboot       func(Cmd) // what wineboot -i leaves in the prefix
	consoleLine    string    // what the fake launcher prints after its own output, as launch-client.sh prints its console log's path
	runCopy        func(Cmd) (int, string)
	scope          func(Cmd) (int, string) // the launcher's effects when it starts; its exit is the launcher's exit code
	launcherProc   *fakeProc
	order          *[]string // when set, each start, wait and signal is appended, beside the run's events
	events         *[]Event
	errOn          string // a command name whose Run or Start returns an error
}

func (f *fakeRunner) checkStartEvent(c Cmd) {
	if f.events != nil {
		last := (*f.events)[len(*f.events)-1]
		if last.Phase != PhaseStart || last.Command != c.String() {
			f.t.Errorf("command %q reached the Runner with no start event before it (last event %+v)", c.String(), last)
		}
	}
}

func (f *fakeRunner) Run(c Cmd) (int, string, error) {
	f.cmds = append(f.cmds, c)
	f.checkStartEvent(c)
	if f.errOn != "" && c.Name == f.errOn {
		return 0, "", errors.New("could not start " + c.Name)
	}
	switch {
	case c.Name == "pgrep":
		return f.pgrepExit, "", nil
	case c.Name == "wineserver":
		return f.wineserverExit, "", nil
	case c.Name == "env" && strings.Contains(c.String(), " wineboot -i"):
		if f.wineboot != nil {
			f.wineboot(c)
		}
		return f.winebootExit, "", nil
	case c.Name == "env" && strings.Contains(c.String(), " wineserver -w"):
		return 0, "", nil
	case strings.HasSuffix(c.Name, "run-copy") || (len(c.Args) > 0 && strings.Contains(c.String(), " -copy ")):
		if f.runCopy != nil {
			exit, out := f.runCopy(c)
			return exit, out, nil
		}
		return 0, "", nil
	}
	f.t.Errorf("unexpected command %q", c.String())
	return 0, "", nil
}

func (f *fakeRunner) Start(c Cmd) (Proc, error) {
	f.started = append(f.started, c)
	f.checkStartEvent(c)
	if f.order != nil {
		*f.order = append(*f.order, "start "+c.Name)
	}
	if f.errOn != "" && c.Name == f.errOn {
		return nil, errors.New("could not start " + c.Name)
	}
	p := &fakeProc{name: c.Name, pid: len(f.started), exitsOnWait: termWait, order: f.order}
	if c.Name == "systemd-run" {
		p.exitsOnWait = launcherExitWait
		if f.launcherProc != nil {
			f.launcherProc.name, f.launcherProc.pid, f.launcherProc.order = c.Name, p.pid, f.order
			p = f.launcherProc
		}
		if f.scope != nil {
			var out string
			p.exit, out = f.scope(c)
			if c.Output != "" { // the launcher's own output, as ExecRunner sends it
				if err := os.WriteFile(c.Output, []byte(out+f.consoleLine), testFileMode); err != nil {
					f.t.Fatal(err)
				}
			}
		}
	}
	f.procs = append(f.procs, p)
	return p, nil
}

// launcher is the launcher's fakeProc, or nil when none started.
func (f *fakeRunner) launcher() *fakeProc {
	for _, p := range f.procs {
		if p.name == "systemd-run" {
			return p
		}
	}
	return nil
}

// fakeProc is a started process that records what it was asked. It exits when a Wait asks for exitsOnWait (a zero exitsOnWait
// never exits by itself), or on the signal diesOn, or on SIGKILL.
type fakeProc struct {
	name         string
	pid          int
	exit         int
	exited       bool
	exitsOnWait  time.Duration
	diesOn       os.Signal
	waits        []time.Duration
	signals      []os.Signal
	signalErr    error
	waitErr      error
	waitErrLate  error // returned by every Wait after the first signal
	unkillable   bool  // SIGKILL does not end it
	goneAtSignal bool  // it exits just before a signal reaches it, so the signal finds no group (signalErr)
	order        *[]string
}

func (p *fakeProc) Wait(d time.Duration) (int, bool, error) {
	p.waits = append(p.waits, d)
	if p.order != nil {
		*p.order = append(*p.order, fmt.Sprintf("wait %s %s", p.name, d))
	}
	if p.waitErr != nil {
		return 0, false, p.waitErr
	}
	if p.waitErrLate != nil && len(p.signals) > 0 {
		return 0, false, p.waitErrLate
	}
	if p.exitsOnWait != 0 && d == p.exitsOnWait {
		p.exited = true
	}
	return p.exit, p.exited, nil
}

func (p *fakeProc) Signal(sig os.Signal) error {
	p.signals = append(p.signals, sig)
	if p.order != nil {
		*p.order = append(*p.order, fmt.Sprintf("signal %s %s", p.name, sig))
	}
	if p.goneAtSignal {
		p.exited = true
	}
	if p.signalErr != nil {
		return p.signalErr
	}
	if (sig == syscall.SIGKILL && !p.unkillable) || (p.diesOn != nil && sig == p.diesOn) {
		p.exited, p.exit = true, signalledExit
	}
	return nil
}

func (p *fakeProc) Pid() int { return p.pid }

// fixture is a fake install, a prefix template, a saved sign-in and a run directory under one temporary work root.
type fixture struct {
	console string // the console log the fake launcher names
	now     time.Time
	sleeps  []time.Duration
	killed  []string // "<pid> <signal>" for each kill of a game process the stop step made
	t       *testing.T
	work    string
	install string
	tmpl    string
	home    string
	cfg     Config
	runner  *fakeRunner
	events  []Event
}

func write(t *testing.T, p, body string, mode os.FileMode) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(p), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte(body), mode); err != nil {
		t.Fatal(err)
	}
}

func newFixture(t *testing.T) *fixture {
	t.Helper()
	work, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	f := &fixture{t: t, work: work, install: filepath.Join(work, "install"), tmpl: filepath.Join(work, "template"), home: filepath.Join(work, "home")}
	game := f.install
	write(t, filepath.Join(game, "bin/win10/echovr.exe"), strings.Repeat("x", installFileBytes), testExeMode)
	write(t, filepath.Join(game, "bin/win10/BugSplat64.dll.gameorig"), "host", testFileMode)
	write(t, filepath.Join(game, "bin/win10/plugins/old.dll"), "plugin", testFileMode)
	write(t, filepath.Join(game, "_local/config.yaml"), "a: 1", testFileMode)
	write(t, filepath.Join(game, "_local/config.json"), "{}", testFileMode)
	write(t, filepath.Join(game, "_local/.credentials.json.bak"), "secret", signInMode)
	write(t, filepath.Join(game, ".wineprefix/system.reg"), "install prefix, never copied", testFileMode)
	nevr := "drive_c/users/u/AppData/Local/nevr/echovr"
	write(t, filepath.Join(f.tmpl, nevr, ".credentials.json"), "template secret", signInMode)
	write(t, filepath.Join(f.tmpl, nevr, "config.yaml"), "x: 1", testFileMode)
	write(t, filepath.Join(f.tmpl, nevr, "plugins/p.dll"), "p", testFileMode)
	write(t, filepath.Join(f.tmpl, nevr, "nevr-runtime.dll"), "r", testFileMode)
	write(t, filepath.Join(f.tmpl, "user.reg"), "reg", testFileMode)
	write(t, filepath.Join(f.home, "Documents/keep.txt"), "home file", testFileMode)
	if err := os.Symlink(filepath.Join(f.home, "Documents"), filepath.Join(f.tmpl, "drive_c/users/u/Documents")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("../u2", filepath.Join(f.tmpl, "drive_c/users/u/Inside")); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(f.tmpl, "drive_c/users/u2"), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(f.tmpl, "dosdevices"), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("/", filepath.Join(f.tmpl, "dosdevices/z:")); err != nil {
		t.Fatal(err)
	}
	saved := filepath.Join(work, "creds/client/.credentials.json")
	write(t, saved, "saved sign-in v1", signInMode)
	f.runner = &fakeRunner{t: t, pgrepExit: 0}
	f.runner.events = &f.events
	f.cfg = Config{
		Install: f.install, PrefixTemplate: f.tmpl, WorkRoot: work, RunDir: filepath.Join(work, "runs/20261127T000000Z"),
		SavedSignIn: saved, Account: "client", Launcher: "/repo/launch-client.sh", LauncherArgs: []string{"--exit-after-login"},
		RunCopy: []string{"go", "-C", "tools", "run", "./cmd/run-copy"}, Display: ":101", UID: fixtureUID, LaunchLock: filepath.Join(work, "game-run.lock"),
		Runner: f.runner, FreeBytes: func(string) (uint64, error) { return plentyOfSpace, nil },
	}
	f.cfg.Log = func(e Event) error { f.events = append(f.events, e); return nil }
	f.cfg.ProcRoot = filepath.Join(work, "proc") // no process: a test adds what it needs
	if err := os.MkdirAll(f.cfg.ProcRoot, testDirMode); err != nil {
		t.Fatal(err)
	}
	f.console = filepath.Join(work, "launcher-scratch", "console.log")
	f.runner.consoleLine = "=== Console log: " + f.console + " ===\n"
	f.runner.wineboot = func(Cmd) { // a fresh prefix: the user folder with its link into the home, and the device link to /
		users := filepath.Join(f.cfg.prefixOfCopy(), "drive_c/users/u")
		if err := os.MkdirAll(users, testDirMode); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink(filepath.Join(f.home, "Documents"), filepath.Join(users, "Documents")); err != nil {
			t.Fatal(err)
		}
		if err := os.MkdirAll(filepath.Join(f.cfg.prefixOfCopy(), "dosdevices"), testDirMode); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink("/", filepath.Join(f.cfg.prefixOfCopy(), "dosdevices/z:")); err != nil {
			t.Fatal(err)
		}
	}
	f.now = time.Unix(0, 0)
	f.cfg.Clock = Clock{Now: func() time.Time { return f.now }, Sleep: func(d time.Duration) { f.sleeps = append(f.sleeps, d); f.now = f.now.Add(d) }}
	f.cfg.Kill = func(pid int, sig syscall.Signal) error {
		f.killed = append(f.killed, fmt.Sprintf("%d %s", pid, signalNames[sig]))
		return nil
	}
	f.runner.runCopy = func(Cmd) (int, string) {
		return 0, "leaves-copy: echovr/.wineprefix/dosdevices/z: -> /\n"
	}
	f.runner.scope = func(Cmd) (int, string) {
		// the game ran: it wrote its main log and the sign-in token rotated
		logDir := filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/AppData/Local/nevr/echovr/logs")
		write(t, filepath.Join(logDir, "nevr-1.jsonl"), `{"msg":"hello"}`+"\n", testFileMode)
		write(t, f.cfg.perRunSignIn(), "saved sign-in v2", signInMode)
		write(t, filepath.Join(f.cfg.CopyRoot(), "echovr/_local/r14logs/session.log"), "r14", testFileMode)
		return 0, ""
	}
	return f
}

func (f *fixture) execute() Result {
	f.t.Helper()
	res, err := Execute(f.cfg)
	if err != nil {
		f.t.Fatal(err)
	}
	return res
}

// digest hashes every file, link and directory name of a tree, so a change anywhere shows.
func digest(t *testing.T, root string) string {
	t.Helper()
	h := sha256.New()
	var lines []string
	err := filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, _ := filepath.Rel(root, p)
		info, _ := d.Info()
		line := rel + " " + info.Mode().String()
		switch {
		case d.Type()&fs.ModeSymlink != 0:
			l, _ := os.Readlink(p)
			line += " -> " + l
		case d.Type().IsRegular():
			b, _ := os.ReadFile(p)
			line += fmt.Sprintf(" %x", sha256.Sum256(b))
		}
		lines = append(lines, line)
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	sort.Strings(lines)
	fmt.Fprint(h, strings.Join(lines, "\n"))
	return fmt.Sprintf("%x", h.Sum(nil))
}

func stepNames(r Result) []string {
	var out []string
	for _, s := range r.Steps {
		out = append(out, s.Name)
	}
	return out
}

func TestAGreenRunRunsTheTenStepsInOrderAndLogsEachCommandBeforeItRuns(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	if res.Verdict != VerdictGreen || res.FailedStep != "" {
		t.Fatalf("verdict %q failed step %q: %+v", res.Verdict, res.FailedStep, res.Steps)
	}
	want := []string{"source", "copy", "prefix", "sign-in in", "scope and display", "scenario", "stop the game", "record", "sign-in out", "end"}
	if got := stepNames(res); strings.Join(got, ",") != strings.Join(want, ",") || len(res.Steps) != stepCount {
		t.Fatalf("steps = %v, want %v", got, want)
	}
	for _, s := range res.Steps {
		if !s.OK || s.Skipped {
			t.Errorf("step %+v", s)
		}
	}
	if len(f.runner.cmds) == 0 {
		t.Fatal("no command ran")
	}
	// the fake Runner itself fails the test when a command arrives without its start event; check the events hold each command twice
	count := map[string]int{}
	for _, e := range f.events {
		if e.Command != "" {
			count[e.Command+"|"+e.Phase]++
		}
	}
	for _, c := range f.runner.cmds {
		if count[c.String()+"|"+PhaseStart] != 1 || count[c.String()+"|"+PhaseEnd] != 1 {
			t.Errorf("command %q: start/end events %d/%d", c.String(), count[c.String()+"|"+PhaseStart], count[c.String()+"|"+PhaseEnd])
		}
	}
}

func TestTheCopyLeavesOutThePrefixAndTheInstallAndTheTemplateAreNotWritten(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	beforeInstall, beforeTemplate := digest(t, f.install), digest(t, f.tmpl)
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if b, err := os.ReadFile(filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/system.reg")); err == nil {
		t.Errorf("the install's own prefix was copied: %q", b)
	}
	if digest(t, f.install) != beforeInstall {
		t.Error("the install changed")
	}
	if digest(t, f.tmpl) != beforeTemplate {
		t.Error("the prefix template changed")
	}
	if _, err := os.Stat(filepath.Join(f.cfg.CopyRoot(), "echovr/bin/win10/echovr.exe")); err != nil {
		t.Errorf("the copy lacks the game: %v", err)
	}
	if _, err := os.Stat(f.cfg.CopyRoot()); err != nil {
		t.Errorf("the engine removed the run's copy: %v", err)
	}
}

func TestTheFreeSpaceCheckNeedsMoreThanTwiceTheInstallWithoutItsPrefix(t *testing.T) {
	f := newFixture(t)
	size := uint64(installFileBytes + len("host") + len("plugin") + len("a: 1") + len("{}") + len("secret"))
	f.cfg.FreeBytes = func(string) (uint64, error) { return size * copyHeadroomFactor, nil }
	res := f.execute()
	if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, "free space") {
		t.Fatalf("at exactly twice: %+v", res)
	}
	f2 := newFixture(t)
	f2.cfg.FreeBytes = func(string) (uint64, error) { return size*copyHeadroomFactor + spaceSlack, nil }
	if res := f2.execute(); res.Verdict != VerdictGreen {
		t.Fatalf("above twice: %+v", res)
	}
}

func TestMakeItSafeLeavesNoConfigPluginOrSignInInTheCopyAndListsWhatMoved(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests check the copy after the run; without it the copy is removed and the checks pass whatever the code does
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	root := filepath.Join(f.cfg.CopyRoot(), "echovr")
	nevr := filepath.Join(root, ".wineprefix/drive_c/users/u/AppData/Local/nevr/echovr")
	for _, p := range []string{
		"_local/config.yaml", "_local/config.json", "_local/.credentials.json.bak", "bin/win10/plugins/old.dll",
	} {
		if _, err := os.Lstat(filepath.Join(root, p)); err == nil {
			t.Errorf("%s is still in the copy", p)
		}
	}
	for _, p := range []string{".credentials.json", "config.yaml", "plugins/p.dll", "nevr-runtime.dll"} {
		if _, err := os.Lstat(filepath.Join(nevr, p)); err == nil {
			t.Errorf("the nevr root still holds %s", p)
		}
	}
	moved := map[string]bool{}
	for _, m := range res.Moved {
		moved[m.From] = true
		if _, err := os.Stat(m.To); err != nil {
			t.Errorf("a moved file is not at %s: %v", m.To, err)
		}
		if !strings.HasPrefix(m.To, filepath.Join(f.cfg.RunDir, holdingName)) {
			t.Errorf("%s went outside the holding directory", m.To)
		}
	}
	for _, p := range []string{filepath.Join(root, "_local/config.yaml"), filepath.Join(nevr, ".credentials.json"), filepath.Join(nevr, "plugins/p.dll")} {
		if !moved[p] {
			t.Errorf("Moved does not list %s", p)
		}
	}
}

func TestBugSplatIsAddedFromTheOriginalWhenTheInstallHasNone(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	res := f.execute()
	b, err := os.ReadFile(filepath.Join(f.cfg.CopyRoot(), "echovr/bin/win10/BugSplat64.dll"))
	if res.Verdict != VerdictGreen || err != nil || string(b) != "host" {
		t.Fatalf("verdict %q, read %q, %v", res.Verdict, b, err)
	}
	g := newFixture(t)
	if err := os.Remove(filepath.Join(g.install, "bin/win10/BugSplat64.dll.gameorig")); err != nil {
		t.Fatal(err)
	}
	if res := g.execute(); res.FailedStep != "copy" {
		t.Fatalf("no BugSplat64.dll and no original: %+v", res)
	}
}

func TestThePrefixHoldsNoLinkIntoAHomeAndKeepsItsDevices(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	docs := filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/Documents")
	info, err := os.Lstat(docs)
	if err != nil || !info.IsDir() {
		t.Fatalf("Documents is %v, %v: want an empty directory", info, err)
	}
	if entries, _ := os.ReadDir(docs); len(entries) != 0 {
		t.Errorf("Documents holds %d entries", len(entries))
	}
	if _, err := os.Readlink(filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/dosdevices/z:")); err != nil {
		t.Errorf("the dosdevices link is gone: %v", err)
	}
	if b, _ := os.ReadFile(filepath.Join(f.home, "Documents/keep.txt")); string(b) != "home file" {
		t.Error("the home folder was touched")
	}
}

func TestRunCopyRefusingTheCopyEndsTheRunAtPrefixAndSkipsTheLaterStepsButEnd(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) { return runCopyFailed, "a sign-in file is in the copy\n" }
	res := f.execute()
	if res.Verdict != VerdictRed || res.FailedStep != "prefix" {
		t.Fatalf("%+v", res)
	}
	skipped := map[string]bool{}
	for _, s := range res.Steps {
		skipped[s.Name] = s.Skipped
	}
	for _, n := range []string{"sign-in in", "scope and display", "record", "sign-in out"} {
		if !skipped[n] {
			t.Errorf("%s ran after the prefix failed", n)
		}
	}
	if skipped["end"] {
		t.Error("end was skipped")
	}
	if len(f.runner.started)+len(f.runner.cmds) != 1 {
		t.Errorf("a command ran after run-copy refused: %v", f.runner.cmds)
	}
}

func TestALinkThatLeavesTheCopyOutsideDosdevicesFailsThePrefixStep(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) {
		return 0, "leaves-copy: /x/echovr/.wineprefix/drive_c/users/u/Documents -> " + filepath.Join(f.home, "Documents") + "\n"
	}
	res := f.execute()
	if res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, dosdevices) {
		t.Fatalf("%+v", res)
	}
}

func TestTheLeavesCopyLinesGoIntoTheResult(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	if len(res.LeavesCopy) != 1 || !strings.Contains(res.LeavesCopy[0], "dosdevices/z:") {
		t.Fatalf("LeavesCopy = %q", res.LeavesCopy)
	}
}

func TestTheSignInIsCopiedInAtOwnerOnlyAndWrittenBackAndNeverLinked(t *testing.T) {
	f := newFixture(t)
	var perRunMode os.FileMode
	var perRunLink bool
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		info, err := os.Lstat(f.cfg.perRunSignIn())
		if err != nil {
			t.Errorf("the per-run sign-in is missing when the game starts: %v", err)
		} else {
			perRunMode, perRunLink = info.Mode().Perm(), info.Mode()&os.ModeSymlink != 0
		}
		return inner(c)
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if perRunMode != signInMode || perRunLink {
		t.Errorf("per-run sign-in mode %v, link %v", perRunMode, perRunLink)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v2" {
		t.Errorf("the saved sign-in is %q after the run: the rotated token was not written back", b)
	}
	if info, err := os.Lstat(f.cfg.SavedSignIn); err != nil || info.Mode()&os.ModeSymlink != 0 || info.Mode().Perm() != signInMode {
		t.Errorf("saved sign-in after the run: %v, %v", info, err)
	}
	if _, err := os.Stat(f.cfg.perRunSignIn()); err == nil {
		t.Error("the per-run sign-in was not removed")
	}
}

func TestASavedSignInItsGroupCanReadIsCopiedAtOwnerOnlyAndByteEqual(t *testing.T) {
	f := newFixture(t)
	if err := os.Chmod(f.cfg.SavedSignIn, groupSharedMode); err != nil {
		t.Fatal(err)
	}
	var mode os.FileMode
	var copied []byte
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		if info, err := os.Lstat(f.cfg.perRunSignIn()); err == nil {
			mode = info.Mode().Perm()
		}
		copied, _ = os.ReadFile(f.cfg.perRunSignIn())
		return inner(c)
	}
	res := f.execute()
	if res.Steps[signInStep].Error != "" || mode != signInMode || string(copied) != "saved sign-in v1" {
		t.Fatalf("sign-in in %+v; copy mode %o content %q", res.Steps[signInStep], mode, copied)
	}
}

func TestTheWriteBackKeepsTheSavedSignInsModeAndBytes(t *testing.T) {
	for _, mode := range []os.FileMode{groupSharedMode, signInMode} {
		f := newFixture(t)
		if err := os.Chmod(f.cfg.SavedSignIn, mode); err != nil {
			t.Fatal(err)
		}
		res := f.execute()
		info, err := os.Lstat(f.cfg.SavedSignIn)
		if err != nil || res.Steps[signInOutStep].Error != "" || info.Mode().Perm() != mode {
			t.Fatalf("mode %o: after the run %v %v, sign-in out %q", mode, info, err, res.Steps[signInOutStep].Error)
		}
		if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v2" {
			t.Errorf("mode %o: the saved sign-in is %q after the write-back", mode, b)
		}
	}
}

func TestCopyFileRefusesALinkOrADirectoryWhereTheFileWas(t *testing.T) {
	dir := t.TempDir()
	real := filepath.Join(dir, "real")
	write(t, real, "secret", signInMode)
	link := filepath.Join(dir, "link")
	if err := os.Symlink(real, link); err != nil {
		t.Fatal(err)
	}
	if err := copyFile(link, filepath.Join(dir, "out-link"), signInMode); err == nil {
		t.Error("a link was read through")
	}
	if err := copyFile(dir, filepath.Join(dir, "out-dir"), signInMode); err == nil || !strings.Contains(err.Error(), "not a regular file") {
		t.Errorf("a directory was copied: %v", err)
	}
	if err := copyFile(real, filepath.Join(dir, "out-real"), signInMode); err != nil {
		t.Errorf("a regular file was refused: %v", err)
	}
}

func TestASavedSignInThisAccountCannotReadIsRefused(t *testing.T) {
	if os.Geteuid() == 0 {
		t.Skip("root reads a file whatever its mode")
	}
	f := newFixture(t)
	if err := os.Chmod(f.cfg.SavedSignIn, unreadableMode); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { os.Chmod(f.cfg.SavedSignIn, signInMode) })
	if res := f.execute(); res.FailedStep != "sign-in in" || !strings.Contains(res.Steps[signInStep].Error, "copying the sign-in in") {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps[signInStep])
	}
}

func TestAFailedWriteBackFailsTheRunAndKeepsThePerRunFileNamed(t *testing.T) {
	f := newFixture(t)
	if err := os.Mkdir(f.cfg.SavedSignIn+".new", testDirMode); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.Verdict != VerdictRed || res.FailedStep != "sign-in out" {
		t.Fatalf("%+v", res)
	}
	if res.SignInKept != f.cfg.perRunSignIn() {
		t.Errorf("SignInKept = %q, want %q", res.SignInKept, f.cfg.perRunSignIn())
	}
	if b, err := os.ReadFile(f.cfg.perRunSignIn()); err != nil || string(b) != "saved sign-in v2" {
		t.Errorf("the per-run file was not kept: %q, %v", b, err)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in changed to %q on a failed write-back", b)
	}
	if !strings.Contains(res.Steps[signInOutStep].Error, f.cfg.perRunSignIn()) {
		t.Errorf("the step error does not name the kept file: %q", res.Steps[signInOutStep].Error)
	}
}

func TestAFailedLauncherIsRedAtTheStopStepAndTheRecordAndTheSignInBackStillRun(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		inner(c)
		return launcherFailed, "ABORT: a run holds the lock\n"
	}
	res := f.execute()
	if res.Verdict != VerdictRed || res.FailedStep != stopStepName || !strings.Contains(res.Steps[stopStep].Error, "the launcher exit 3") {
		t.Fatalf("%+v", res)
	}
	for _, s := range res.Steps {
		switch s.Name {
		case "record", "sign-in out", "end":
			if s.Skipped || !s.OK {
				t.Errorf("%s: %+v", s.Name, s)
			}
		}
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v2" {
		t.Errorf("the sign-in was not written back after a failed run: %q", b)
	}
	if _, err := os.Stat(filepath.Join(f.cfg.RunDir, evidenceName, "nevr-1.jsonl")); err != nil {
		t.Errorf("the log was not copied out: %v", err)
	}
}

func TestTheScopeCommandForTheAccountItselfAndForAnotherSessionsSudo(t *testing.T) {
	f := newFixture(t)
	own := f.cfg.ScopeCommand()
	if own.Name != "systemd-run" || strings.Join(own.Args[:scopeFlagCount], " ") != "--user --scope --slice=nevr-live.slice" {
		t.Fatalf("own form: %v", own)
	}
	line := own.String()
	for _, want := range []string{
		fmt.Sprintf("XDG_RUNTIME_DIR=/run/user/%d", fixtureUID), fmt.Sprintf("DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/%d/bus", fixtureUID),
		"env -u WAYLAND_DISPLAY", "NEVR_GAME_ROOT=" + f.cfg.CopyRoot(), "NEVR_RUNTIME_WORK_ROOT=" + f.cfg.perRunWork(),
		"NEVR_LAUNCH_LOCK=" + f.cfg.LaunchLock, "DISPLAY=:101", "/repo/launch-client.sh --creds client --game-arg -noaudio --exit-after-login",
	} {
		if !strings.Contains(line, want) {
			t.Errorf("own form lacks %q:\n%s", want, line)
		}
	}
	f.cfg.RunAs = "nevr-build"
	other := f.cfg.ScopeCommand()
	oline := other.String()
	if len(other.Env) != 0 {
		t.Errorf("the sudo form sets the bus variables: %v", other.Env)
	}
	sudo, display := strings.Index(oline, "sudo -n -u nevr-build"), strings.Index(oline, "DISPLAY=:101")
	if sudo < 0 || display < sudo {
		t.Errorf("sudo form: DISPLAY must be set after sudo:\n%s", oline)
	}
	if strings.Index(oline, "--slice=nevr-live.slice") < 0 || strings.Index(oline, "--slice=nevr-live.slice") > sudo {
		t.Errorf("the scope must start before sudo:\n%s", oline)
	}
}

func TestTheLaunchersWorkRootIsTheRunsAndItsStoreIsThePerRunCopy(t *testing.T) {
	f := newFixture(t)
	c := f.cfg.ScopeCommand()
	line := c.String()
	root := ""
	for _, arg := range c.Args {
		if v, ok := strings.CutPrefix(arg, "NEVR_RUNTIME_WORK_ROOT="); ok {
			root = v
		}
	}
	if root == "" || strings.Contains(line, " NEVR_WORK_ROOT=") {
		t.Fatalf("the launcher's work root is not NEVR_RUNTIME_WORK_ROOT alone:\n%s", line)
	}
	// tools/lib/game_install.sh creds_store_file: "$NEVR_RUNTIME_WORK_ROOT/creds/$account/.credentials.json"
	if store := root + "/creds/" + f.cfg.Account + "/.credentials.json"; f.cfg.perRunSignIn() != store {
		t.Errorf("the per-run copy %s is not the launcher's store %s", f.cfg.perRunSignIn(), store)
	}
	if !strings.Contains(line, " --creds "+f.cfg.Account+" ") {
		t.Errorf("the launcher is not told to use the store: %s", line)
	}
}

func TestTheDisplayServerStartsOnlyWhenNoneRuns(t *testing.T) {
	f := newFixture(t)
	f.execute()
	if len(f.runner.started) != 1 || f.runner.started[0].Name != "systemd-run" {
		t.Errorf("Xvfb started with one running: %v", f.runner.started)
	}
	g := newFixture(t)
	g.runner.pgrepExit = 1
	g.execute()
	if len(g.runner.started) != 1+1 || g.runner.started[0].Name != "Xvfb" || g.runner.started[0].Args[0] != ":101" {
		t.Errorf("started = %v", g.runner.started)
	}
}

func TestTheRecordStepFailsWhenTheCopyHoldsNoMainLog(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		exit, out := inner(c)
		if err := os.Remove(filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/AppData/Local/nevr/echovr/logs/nevr-1.jsonl")); err != nil {
			t.Fatal(err)
		}
		return exit, out
	}
	res := f.execute()
	if res.FailedStep != "record" {
		t.Fatalf("%+v", res)
	}
}

func TestAConfigMissingARequiredFieldIsAnErrorNotARun(t *testing.T) {
	for _, field := range []string{"Runner", "Install", "WorkRoot", "RunDir", "SavedSignIn", "Account", "Launcher", "Display", "RunCopy", "LaunchLock"} {
		f := newFixture(t)
		switch field {
		case "Runner":
			f.cfg.Runner = nil
		case "Install":
			f.cfg.Install = ""
		case "WorkRoot":
			f.cfg.WorkRoot = ""
		case "RunDir":
			f.cfg.RunDir = ""
		case "SavedSignIn":
			f.cfg.SavedSignIn = ""
		case "Account":
			f.cfg.Account = ""
		case "Launcher":
			f.cfg.Launcher = ""
		case "Display":
			f.cfg.Display = ""
		case "RunCopy":
			f.cfg.RunCopy = nil
		case "LaunchLock":
			f.cfg.LaunchLock = ""
		}
		if _, err := Execute(f.cfg); err == nil {
			t.Errorf("a Config with no %s started a run", field)
		}
	}
}

func TestOnlyTheGameFolderIsMadeSafeInTheCopyStep(t *testing.T) {
	// a failure of the copy step itself (after its copy) still leaves the game folder safe
	g := newFixture(t)
	g.cfg.KeepGame = true // these tests check the copy after the run; without it the copy is removed and the checks pass whatever the code does
	g.cfg.FreeBytes = func(string) (uint64, error) { return plentyOfSpace, nil }
	if err := os.Remove(filepath.Join(g.install, "bin/win10/BugSplat64.dll.gameorig")); err != nil {
		t.Fatal(err)
	}
	res := g.execute()
	if res.FailedStep != "copy" {
		t.Fatalf("%+v", res)
	}
	if _, err := os.Lstat(filepath.Join(g.cfg.CopyRoot(), "echovr/_local/config.yaml")); err == nil {
		t.Error("the copy step failed with config.yaml still in the copy")
	}
	if len(res.Moved) == 0 {
		t.Error("the copy step moved nothing")
	}
}

func TestTheFirstFailedStepIsTheOneNamedEvenWhenALaterOneFailsToo(t *testing.T) {
	f := newFixture(t)
	if err := os.Mkdir(f.cfg.SavedSignIn+".new", testDirMode); err != nil {
		t.Fatal(err)
	}
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		inner(c)
		return launcherFailed, "no\n"
	}
	res := f.execute()
	if res.FailedStep != stopStepName {
		t.Fatalf("FailedStep = %q, want the first failure", res.FailedStep)
	}
	if res.Steps[signInOutStep].OK {
		t.Error("the write-back should have failed too")
	}
}

func TestASavedSignInThatIsADirectoryIsRefusedAsNotAFile(t *testing.T) {
	f := newFixture(t)
	if err := os.Remove(f.cfg.SavedSignIn); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(f.cfg.SavedSignIn, dirMode); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.FailedStep != "sign-in in" || !strings.Contains(res.Steps[signInStep].Error, "regular file") {
		t.Fatalf("%+v", res)
	}
}

func TestAPrefixTemplateThatIsNotADirectoryOrAMissingGameEndsTheRunAtSource(t *testing.T) {
	f := newFixture(t)
	f.cfg.PrefixTemplate = filepath.Join(f.work, "no-template")
	if res := f.execute(); res.FailedStep != "source" || !strings.Contains(res.Steps[0].Error, "is not a directory") {
		t.Fatalf("%+v", res)
	}
	g := newFixture(t)
	if err := os.Remove(filepath.Join(g.install, "bin/win10/echovr.exe")); err != nil {
		t.Fatal(err)
	}
	if res := g.execute(); res.FailedStep != "source" || !strings.Contains(res.Steps[0].Error, "the install is the game directory") {
		t.Fatalf("%+v", res)
	}
}

func TestAnInstallThatHoldsTheGameUnderEchovrIsRefusedNamingTheLayout(t *testing.T) {
	f := newFixture(t)
	nested := filepath.Join(f.work, "holder")
	if err := os.MkdirAll(nested, testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Rename(f.install, filepath.Join(nested, "echovr")); err != nil {
		t.Fatal(err)
	}
	f.cfg.Install = nested
	res := f.execute()
	if e := res.Steps[0].Error; res.FailedStep != "source" || !strings.Contains(e, "the layout of a copy") || !strings.Contains(e, filepath.Join(nested, "echovr")) {
		t.Fatalf("%q: %q", res.FailedStep, e)
	}
	if err := InstallLayout(filepath.Join(nested, "echovr")); err != nil {
		t.Errorf("the game directory itself was refused: %v", err)
	}
}

func TestWithoutAPrefixTemplateTheRunMakesAFreshPrefixWithWinebootThenWaitsForItsServer(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	f.cfg.PrefixTemplate = ""
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps)
	}
	p := winePrefixVar + f.cfg.prefixOfCopy()
	want := []string{"env -u DISPLAY -u WAYLAND_DISPLAY " + p + " WINEDEBUG=-all wineboot -i", "env " + p + " wineserver -w"}
	if got := res.Steps[prefixStep].Commands; len(got) < len(want) || got[0] != want[0] || got[1] != want[1] {
		t.Fatalf("prefix commands %v, want %v first", got, want)
	}
	if _, err := os.Lstat(filepath.Join(f.cfg.prefixOfCopy(), "drive_c/users/u/Documents")); err != nil {
		t.Fatalf("the fresh prefix: %v", err)
	}
	if info, _ := os.Lstat(filepath.Join(f.cfg.prefixOfCopy(), "drive_c/users/u/Documents")); info.Mode()&os.ModeSymlink != 0 {
		t.Error("the fresh prefix's home link was left")
	}
	if b, _ := os.ReadFile(filepath.Join(f.home, "Documents/keep.txt")); string(b) != "home file" {
		t.Errorf("the home was written: %q", b)
	}
}

func TestAWinebootThatFailsOrCannotRunFailsThePrefixStep(t *testing.T) {
	f := newFixture(t)
	f.cfg.PrefixTemplate = ""
	f.runner.winebootExit = launcherFailed
	if res := f.execute(); res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, "wineboot -i exit 3") {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps[prefixStep])
	}
	for _, c := range f.runner.cmds {
		if strings.Contains(c.String(), "wineserver -w") {
			t.Errorf("wineserver -w ran after wineboot failed: %s", c.String())
		}
	}
	g := newFixture(t)
	g.cfg.PrefixTemplate = ""
	g.runner.errOn = "env"
	if res := g.execute(); res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, "could not run") {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps[prefixStep])
	}
}

func TestAFreshPrefixWithALinkIntoTheInstallEndsThePrefixStep(t *testing.T) {
	f := newFixture(t)
	f.cfg.PrefixTemplate = ""
	inner := f.runner.wineboot
	f.runner.wineboot = func(c Cmd) {
		inner(c)
		if err := os.Symlink(filepath.Join(f.install, "bin"), filepath.Join(f.cfg.prefixOfCopy(), "alias")); err != nil {
			t.Fatal(err)
		}
	}
	if res := f.execute(); res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, "link into") {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps[prefixStep])
	}
}

func TestALinkInsideTheCopyIsKept(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	f.execute()
	got, err := os.Readlink(filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/Inside"))
	if err != nil || got != "../u2" {
		t.Fatalf("the in-copy link is %q, %v", got, err)
	}
}

func TestASavedSignInThatIsALinkIsRefused(t *testing.T) {
	f := newFixture(t)
	real := filepath.Join(f.work, "elsewhere.json")
	write(t, real, "secret", signInMode)
	if err := os.Remove(f.cfg.SavedSignIn); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(real, f.cfg.SavedSignIn); err != nil {
		t.Fatal(err)
	}
	if res := f.execute(); res.FailedStep != "sign-in in" {
		t.Fatalf("%+v", res)
	}
}

func TestTheGamesR14LogsAreCopiedOutWithTheMainLog(t *testing.T) {
	f := newFixture(t)
	f.execute()
	for _, p := range []string{"nevr-1.jsonl", "r14logs/session.log"} {
		if _, err := os.Stat(filepath.Join(f.cfg.RunDir, evidenceName, p)); err != nil {
			t.Errorf("evidence lacks %s: %v", p, err)
		}
	}
}

func TestTheWriteBackIsComparedByteForByte(t *testing.T) {
	f := newFixture(t)
	f.cfg.ReadFile = func(p string) ([]byte, error) {
		b, err := os.ReadFile(p)
		if p == f.cfg.SavedSignIn {
			b = append(b, 'x')
		}
		return b, err
	}
	res := f.execute()
	if res.FailedStep != "sign-in out" || !strings.Contains(res.Steps[signInOutStep].Error, "differs") || res.SignInKept == "" {
		t.Fatalf("%+v", res)
	}
}

func TestFreeBytesOfReadsTheFileSystemOfAPath(t *testing.T) {
	free, err := FreeBytesOf(t.TempDir())
	if err != nil || free == 0 {
		t.Fatalf("FreeBytesOf = %d, %v", free, err)
	}
	if _, err := FreeBytesOf(filepath.Join(t.TempDir(), "missing")); err == nil {
		t.Fatal("a missing path has free space")
	}
}

func TestALinkIntoTheInstallEndsTheCopyStepAndNothingIsMovedOutOfTheInstall(t *testing.T) {
	f := newFixture(t)
	game := f.install
	if err := os.Rename(filepath.Join(game, "_local"), filepath.Join(game, "reallocal")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(game, "reallocal"), filepath.Join(game, "_local")); err != nil {
		t.Fatal(err)
	}
	before := digest(t, f.install)
	res := f.execute()
	if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, "link into the install") {
		t.Fatalf("%+v", res)
	}
	if digest(t, f.install) != before {
		t.Error("the install changed")
	}
	if len(res.Moved) != 0 {
		t.Errorf("files were moved: %v", res.Moved)
	}
}

func TestALinkIntoTheTemplateEndsThePrefixStepAndTheTemplateIsUntouched(t *testing.T) {
	f := newFixture(t)
	nevr := filepath.Join(f.tmpl, "drive_c/users/u/AppData/Local/nevr/echovr")
	if err := os.Symlink(nevr, filepath.Join(f.tmpl, "drive_c/users/u/Alias")); err != nil {
		t.Fatal(err)
	}
	before := digest(t, f.tmpl)
	res := f.execute()
	if res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, "link into") {
		t.Fatalf("%+v", res)
	}
	if digest(t, f.tmpl) != before {
		t.Error("the template changed")
	}
}

func TestMakeSafeRefusesToMoveThroughALinkThatLeavesTheCopy(t *testing.T) {
	root := t.TempDir()
	outside := t.TempDir()
	write(t, filepath.Join(outside, "config.yaml"), "outside", testFileMode)
	if err := os.MkdirAll(filepath.Join(root, "echovr"), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(outside, filepath.Join(root, "echovr/_local")); err != nil {
		t.Fatal(err)
	}
	moves, err := makeSafe(root, filepath.Join(t.TempDir(), holdingName), partGame)
	if err == nil || len(moves) != 0 {
		t.Fatalf("moves %v, err %v: a file outside the copy was moved", moves, err)
	}
	if _, serr := os.Stat(filepath.Join(outside, "config.yaml")); serr != nil {
		t.Errorf("the outside file is gone: %v", serr)
	}
}

func TestASignInInThatFailsLeavesTheSavedSignInAsItWas(t *testing.T) {
	f := newFixture(t)
	inner := f.cfg.Log
	f.cfg.Log = func(e Event) error {
		err := inner(e)
		if e.Step == "sign-in in" && e.Phase == PhaseStart && e.Command == "" {
			write(t, f.cfg.perRunSignIn(), "stale", signInMode) // a file already stands where the per-run sign-in goes
		}
		return err
	}
	res := f.execute()
	if res.FailedStep != "sign-in in" {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in is %q: a failed sign-in in was written back", b)
	}
}

func TestAnExistingTemporaryFileStopsTheWriteBackAndIsLeftAlone(t *testing.T) {
	f := newFixture(t)
	tmp := f.cfg.SavedSignIn + ".new"
	write(t, tmp, "stale", readableMode)
	res := f.execute()
	if res.FailedStep != "sign-in out" || !strings.Contains(res.Steps[signInOutStep].Error, tmp) {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(tmp); string(b) != "stale" {
		t.Errorf("the existing file was written through: %q", b)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in changed to %q", b)
	}
	g := newFixture(t)
	target := filepath.Join(g.work, "elsewhere")
	write(t, target, "elsewhere", testFileMode)
	if err := os.Symlink(target, g.cfg.SavedSignIn+".new"); err != nil {
		t.Fatal(err)
	}
	if res := g.execute(); res.FailedStep != "sign-in out" {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(target); string(b) != "elsewhere" {
		t.Errorf("the sign-in was written through a link: %q", b)
	}
}

func TestALeavesCopyLineIsJudgedByItsLinkNotByItsTarget(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) {
		return 0, "leaves-copy: echovr/.wineprefix/drive_c/users/u/AppData/x -> " + filepath.Join(f.home, "other/.wine/dosdevices/c:/x") + "\n"
	}
	if res := f.execute(); res.FailedStep != "prefix" {
		t.Fatalf("%+v", res)
	}
}

func TestTheDisplayCheckNamesTheRunsDisplay(t *testing.T) {
	f := newFixture(t)
	f.cfg.Display = ":102"
	f.execute()
	for _, c := range f.runner.cmds {
		if c.Name == "pgrep" {
			if got := strings.Join(c.Args, " "); got != "-f Xvfb :102( |$)" {
				t.Errorf("pgrep args %q", got)
			}
			return
		}
	}
	t.Error("no pgrep ran")
}

func TestAPanickingRunnerEndsThatStepAndTheSignInIsStillWrittenBack(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		inner(c)
		panic("the runner broke")
	}
	res := f.execute()
	if res.FailedStep != "scope and display" || !strings.Contains(res.Steps[scopeStep].Error, "panicked") {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v2" {
		t.Errorf("the sign-in was not written back after a panic: %q", b)
	}
}

func TestTheResultNamesTheHoldingDirectoryTheSeatRemoves(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	if res.Holding != filepath.Join(f.cfg.RunDir, holdingName) {
		t.Fatalf("Holding = %q", res.Holding)
	}
	if _, err := os.Stat(res.Holding); err != nil {
		t.Errorf("the holding directory is missing: %v", err)
	}
}

func TestAnInstallThatIsALinkIsCopiedFromWhereItPointsAndNothingIsWrittenThere(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	real := filepath.Join(f.work, "real-echovr")
	if err := os.Rename(f.install, real); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(real, f.install); err != nil {
		t.Fatal(err)
	}
	if err := os.Remove(filepath.Join(real, "bin/win10/BugSplat64.dll.gameorig")); err != nil {
		t.Fatal(err)
	}
	write(t, filepath.Join(real, "bin/win10/BugSplat64.dll"), "host", testFileMode)
	before := digest(t, real)
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if digest(t, real) != before {
		t.Error("the install behind the link was written")
	}
	if l, err := os.Lstat(filepath.Join(f.cfg.CopyRoot(), "echovr")); err != nil || l.Mode()&os.ModeSymlink != 0 {
		t.Errorf("the copy's echovr is %v, %v: want a directory", l, err)
	}
}

func TestABinFolderThatLinksOutOfTheCopyEndsTheCopyStepBeforeAnyWriteThroughIt(t *testing.T) {
	f := newFixture(t)
	outside := filepath.Join(f.work, "outside-bin")
	win10 := filepath.Join(f.install, "bin/win10")
	if err := os.Rename(win10, outside); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(outside, win10); err != nil {
		t.Fatal(err)
	}
	before := digest(t, outside)
	res := f.execute()
	if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, "leave") {
		t.Fatalf("%+v", res)
	}
	if digest(t, outside) != before {
		t.Error("a file was written through the link")
	}
}

func TestALeavesCopyLinkWithDosdevicesDeeperInItsPathIsRefused(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) {
		return 0, "leaves-copy: echovr/.wineprefix/drive_c/x/dosdevices/y -> /somewhere\n"
	}
	if res := f.execute(); res.FailedStep != "prefix" {
		t.Fatalf("%+v", res)
	}
}

func TestAnEmptyPerRunSignInIsNotWrittenOverTheSavedOne(t *testing.T) {
	f := newFixture(t)
	f.runner.scope = func(Cmd) (int, string) {
		write(t, f.cfg.perRunSignIn(), "", signInMode)
		write(t, filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/AppData/Local/nevr/echovr/logs/nevr-1.jsonl"), "{}\n", testFileMode)
		return 0, ""
	}
	res := f.execute()
	if res.FailedStep != "sign-in out" || res.SignInKept == "" {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in is %q", b)
	}
}

func TestAnAccountNameThatIsAPathAndAZeroUIDAreRefused(t *testing.T) {
	f := newFixture(t)
	f.cfg.Account = "../x"
	if _, err := Execute(f.cfg); err == nil {
		t.Error("an account name with .. started a run")
	}
	g := newFixture(t)
	g.cfg.UID = 0
	if _, err := Execute(g.cfg); err == nil {
		t.Error("a zero uid started a run in the own-account form")
	}
	h := newFixture(t)
	h.cfg.UID = 0
	h.cfg.RunAs = "nevr-build"
	if _, err := Execute(h.cfg); err != nil {
		t.Errorf("the sudo form needs no uid: %v", err)
	}
}

func TestAPrefixTemplateThatIsALinkIsCopiedFromWhereItPointsAndLeftAlone(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	real := filepath.Join(f.work, "template-real")
	if err := os.Rename(f.tmpl, real); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(real, f.tmpl); err != nil {
		t.Fatal(err)
	}
	before := digest(t, real)
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if digest(t, real) != before {
		t.Error("the template behind the link changed")
	}
	if l, err := os.Lstat(filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix")); err != nil || l.Mode()&os.ModeSymlink != 0 {
		t.Errorf("the copy's prefix is %v, %v: want a directory", l, err)
	}
}

// The home-link pass writes only inside the copy: a link in the path to a user folder is refused before anything is removed.
func TestAUserFolderOrDriveCThatLinksOutOfTheCopyIsRefusedAndNothingOutsideChanges(t *testing.T) {
	for _, shape := range []string{"user", "drive_c"} {
		f := newFixture(t)
		elsewhere := filepath.Join(f.work, "elsewhere-"+shape)
		write(t, filepath.Join(f.home, "Documents/x"), "x", testFileMode)
		switch shape {
		case "user":
			if err := os.MkdirAll(elsewhere, testDirMode); err != nil {
				t.Fatal(err)
			}
			if err := os.Symlink(filepath.Join(f.home, "Documents"), filepath.Join(elsewhere, "Docs")); err != nil {
				t.Fatal(err)
			}
			if err := os.Symlink(elsewhere, filepath.Join(f.tmpl, "drive_c/users/v")); err != nil {
				t.Fatal(err)
			}
		case "drive_c":
			if err := os.Rename(filepath.Join(f.tmpl, "drive_c"), elsewhere); err != nil {
				t.Fatal(err)
			}
			if err := os.Symlink(elsewhere, filepath.Join(f.tmpl, "drive_c")); err != nil {
				t.Fatal(err)
			}
			if err := os.RemoveAll(filepath.Join(elsewhere, "users/u/AppData")); err != nil {
				t.Fatal(err) // no nevr-root files: the home-link pass, not make-safe, is what this shape reaches
			}
			if err := os.Symlink(filepath.Join(f.home, "Documents"), filepath.Join(elsewhere, "users/u/Docs")); err != nil {
				t.Fatal(err)
			}
		}
		before := digest(t, f.work+"/elsewhere-"+shape)
		res := f.execute()
		if res.FailedStep != "prefix" {
			t.Fatalf("%s: %+v", shape, res)
		}
		if digest(t, f.work+"/elsewhere-"+shape) != before {
			t.Errorf("%s: a link outside the copy was changed", shape)
		}
	}
}

func TestAnInstallWhoseWineprefixIsALinkStillCopiesTheRestOfTheGame(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	game := f.install
	aside := filepath.Join(f.work, "prefix-aside")
	if err := os.Rename(filepath.Join(game, ".wineprefix"), aside); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(aside, filepath.Join(game, ".wineprefix")); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if _, err := os.Stat(filepath.Join(f.cfg.CopyRoot(), "echovr/bin/win10/echovr.exe")); err != nil {
		t.Errorf("the game is missing from the copy: %v", err)
	}
}

func TestALeavesCopyLinkWhoseTargetNamesTheFullDosdevicesPathIsStillRefused(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) {
		return 0, "leaves-copy: echovr/.wineprefix/drive_c/users/u/x -> /other/copy/echovr/.wineprefix/dosdevices/c:\n"
	}
	if res := f.execute(); res.FailedStep != "prefix" {
		t.Fatalf("%+v", res)
	}
}

func TestARunDirThatAlreadyExistsIsRefused(t *testing.T) {
	f := newFixture(t)
	if err := os.MkdirAll(f.cfg.RunDir, testDirMode); err != nil {
		t.Fatal(err)
	}
	if _, err := Execute(f.cfg); err == nil {
		t.Fatal("a run started in a directory that exists")
	}
}

func TestTwoRunsWithOneRunDirTheSecondIsRefused(t *testing.T) {
	f := newFixture(t)
	f.execute()
	if _, err := Execute(f.cfg); err == nil || !strings.Contains(err.Error(), "a directory of its own") {
		t.Fatalf("the second run with the first's RunDir: %v", err)
	}
}

func TestTreeSizeCountsWhatFollowsASkippedFile(t *testing.T) {
	root := t.TempDir()
	write(t, filepath.Join(root, "a-skipped"), "ignored", testFileMode)
	write(t, filepath.Join(root, "b-counted"), "12345", testFileMode)
	got, err := treeSize(root, map[string]bool{"a-skipped": true}, nil)
	if err != nil || got != int64(len("12345")) {
		t.Fatalf("treeSize = %d, %v: want %d", got, err, len("12345"))
	}
}

func TestALinkIntoWhereALinkedInstallPointsEndsTheCopyStep(t *testing.T) {
	f := newFixture(t)
	real := filepath.Join(f.work, "real-echovr")
	if err := os.Rename(f.install, real); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(real, f.install); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(real, "bin"), filepath.Join(real, "alias")); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, "link into the install") {
		t.Fatalf("%+v", res)
	}
}

func TestALinkIntoWhereALinkedInstallPointsEndsThePrefixStepToo(t *testing.T) {
	f := newFixture(t)
	real := filepath.Join(f.work, "real-echovr")
	if err := os.Rename(f.install, real); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(real, f.install); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(real, "bin"), filepath.Join(f.tmpl, "alias")); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.FailedStep != "prefix" || !strings.Contains(res.Steps[prefixStep].Error, "link into") {
		t.Fatalf("%+v", res)
	}
}

func TestLinksIntoSeesADanglingLinkWhoseTextLandsInTheSourceAndAFollowedLoop(t *testing.T) {
	root, src := t.TempDir(), t.TempDir()
	if err := os.MkdirAll(filepath.Join(root, "echovr", "_local"), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(src, "not-there-yet"), filepath.Join(root, "echovr", "_local", "x.log")); err != nil {
		t.Fatal(err)
	}
	bad, err := linksInto(root, src)
	if err != nil || len(bad) != 1 || !strings.HasPrefix(bad[0], "echovr/_local/x.log -> ") {
		t.Fatalf("%v, %v", bad, err)
	}
	if err := os.Symlink("b", filepath.Join(root, "a")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("a", filepath.Join(root, "b")); err != nil {
		t.Fatal(err)
	}
	if _, err := linksInto(root, src); err == nil {
		t.Error("a loop of links was passed over")
	}
}
