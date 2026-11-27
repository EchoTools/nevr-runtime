// Command quest-run runs a Quest build unattended over adb and brings its log back (#1202, docs/adr/0025-quest-autopilot-route.md).
//
//	quest-run probe  [--serial S] [--out DIR]
//	quest-run launch [--serial S] [--out DIR] [--apk FILE] [--args "-mp"] [--lobby REGEX] [--timeout SECONDS]
//	quest-run pull   [--serial S] [--out DIR] [--run RUNDIR]
//	quest-run stop   [--serial S] [--out DIR]
//
// Nobody wears the headset and no controller is held: probe reads the headset's facts and a screenshot and changes
// nothing; launch makes the headset act as worn (Meta's proximity broadcast), force-stops the game, clears logcat, starts
// the game with its command line in the launch intent's `args` extra, and returns when the lobby line appears in logcat
// (the game keeps running), or when Horizon OS blocks the launch (a controller-required or a system dialog line: the run
// stops, the screen and the window state are saved as evidence), or at the timeout; pull saves the run's log and logcat;
// stop force-stops the game and gives the sensor back. The headset is put back on every way out of a launch that did not
// reach the lobby. Nothing is written to the headset except what the adb commands in internal/questrun name.
//
// Every run is a directory under <work root>/quest-run/ (or --out) with events.jsonl, logcat.txt and the evidence files;
// current.json names the run `pull` and `stop` act on. Exit codes: 0 done, 1 failed, 2 usage or no headset, 3 the launch
// was blocked, 4 the lobby did not appear before the timeout, 74 the tool's own run log failed (internal/runlog).
package main

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/questrun"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
)

const (
	tool = "quest-run"

	exitDone    = 0
	exitFailed  = 1
	exitUsage   = 2
	exitBlocked = 3
	exitTimeout = 4

	defaultAdb        = "adb"
	defaultGameArgs   = "-mp"
	defaultTimeoutS   = 300
	defaultAdbTimeout = 60
	stateName         = "current.json"
	eventsName        = "events.jsonl"
	logcatName        = "logcat.txt"
	runLogName        = "run-log.jsonl"
	screenName        = "screen.png"
	windowName        = "dumpsys-window.txt"
	outDirName        = "quest-run"
	dirPerm           = 0o755
	filePerm          = 0o644
	scannerBuffer     = 1 << 20
	outputTail        = 400
	startTail         = 300
	waitDelayS        = 2
	stampLayout       = "20060102T150405Z"
	dirReadme         = "Unattended Quest runs (tools/cmd/quest-run): one folder per run with events.jsonl, logcat.txt and the evidence files."
	dirRemoved        = "each run folder when the commit or report that cites it is closed; the run's events.jsonl is evidence until then."
)

func main() {
	os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr))
}

func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation(tool, args, getenv, stderr, func(log *slog.Logger) int {
		ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
		defer stop()
		return command(ctx, args, getenv, stdout, stderr, log)
	})
}

// adb is one headset reached through one adb binary.
type adb struct {
	bin     string
	serial  string
	pkg     string
	timeout time.Duration
	ev      *events
}

func (a *adb) base() []string {
	if a.serial == "" {
		return nil
	}
	return []string{"-s", a.serial}
}

// run executes one adb command and returns its standard output. Every command is an event in events.jsonl.
func (a *adb) run(ctx context.Context, args ...string) (string, error) {
	cctx, cancel := context.WithTimeout(ctx, a.timeout)
	defer cancel()
	cmd := exec.CommandContext(cctx, a.bin, append(a.base(), args...)...)
	var out, errb strings.Builder
	cmd.Stdout, cmd.Stderr = &out, &errb
	err := cmd.Run()
	a.ev.write("adb", map[string]any{"args": args, "ok": err == nil, "output": tail(out.String()+errb.String(), outputTail)})
	if err != nil {
		return out.String(), fmt.Errorf("adb %s: %w: %s", strings.Join(args, " "), err, strings.TrimSpace(errb.String()))
	}
	return out.String(), nil
}

// runTo is run with the standard output written to a file (a screenshot is binary).
func (a *adb) runTo(ctx context.Context, path string, args ...string) error {
	cctx, cancel := context.WithTimeout(ctx, a.timeout)
	defer cancel()
	f, err := os.Create(path)
	if err != nil {
		return err
	}
	defer f.Close()
	cmd := exec.CommandContext(cctx, a.bin, append(a.base(), args...)...)
	cmd.Stdout = f
	err = cmd.Run()
	a.ev.write("adb", map[string]any{"args": args, "ok": err == nil, "saved": path})
	return err
}

func tail(s string, n int) string {
	s = strings.TrimSpace(s)
	if len(s) > n {
		return s[len(s)-n:]
	}
	return s
}

// events is the run's events.jsonl: one JSON object per line, flushed as it is written.
type events struct {
	f   *os.File
	run string
}

func (e *events) write(event string, fields map[string]any) {
	if e == nil || e.f == nil {
		return
	}
	rec := map[string]any{"ts": time.Now().UTC().Format(time.RFC3339Nano), "run": e.run, "event": event}
	for k, v := range fields {
		rec[k] = v
	}
	b, _ := json.Marshal(rec)
	_, _ = e.f.Write(append(b, '\n'))
}

type state struct {
	RunDir     string `json:"run_dir"`
	Serial     string `json:"serial"`
	Overridden bool   `json:"sensor_overridden"`
}

func command(ctx context.Context, args []string, getenv func(string) string, stdout, stderr io.Writer, log *slog.Logger) int {
	if len(args) == 0 {
		fmt.Fprintln(stderr, "usage: quest-run probe|launch|pull|stop [flags]")
		return exitUsage
	}
	sub := args[0]
	if sub == "auth" {
		return authCmd(ctx, args[1:], getenv, stdout, stderr, log)
	}
	fs := flag.NewFlagSet(sub, flag.ContinueOnError)
	fs.SetOutput(stderr)
	adbBin := fs.String("adb", defaultAdb, "the adb to use")
	serial := fs.String("serial", "", "the adb serial of the headset (default: the one ready)")
	outDir := fs.String("out", "", "the output directory (default: quest-run/ under the work root)")
	adbTimeout := fs.Int("adb-timeout", defaultAdbTimeout, "seconds each adb command may take")
	apk := fs.String("apk", "", "launch: an APK to install first (default: the installed build)")
	gameArgs := fs.String("args", defaultGameArgs, "launch: the game's command line, passed as the launch intent's args extra")
	lobby := fs.String("lobby", questrun.DefaultLobbyPattern, "launch: the logcat pattern that means the lobby was reached")
	timeout := fs.Int("timeout", defaultTimeoutS, "launch: seconds to wait for the lobby")
	runDir := fs.String("run", "", "pull: the run folder (default: the one current.json names)")
	if err := fs.Parse(args[1:]); err != nil {
		return exitUsage
	}
	root := *outDir
	if root == "" {
		wr, err := runroot.WorkRoot(getenv)
		if err != nil {
			fmt.Fprintf(stderr, "%s: %v\n", tool, err)
			return exitUsage
		}
		root = filepath.Join(wr, outDirName)
	}
	if err := os.MkdirAll(root, dirPerm); err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	readme := filepath.Join(root, "README.md")
	if _, err := os.Stat(readme); err != nil {
		_ = os.WriteFile(readme, []byte("What: "+dirReadme+"\nWhose: "+readmeOwner(getenv)+"\nRemoved: "+dirRemoved+"\n"), filePerm)
	}
	a := &adb{bin: *adbBin, serial: *serial, pkg: questrun.DefaultPackage, timeout: time.Duration(*adbTimeout) * time.Second}
	switch sub {
	case "probe":
		return probe(ctx, a, root, stdout, stderr, log)
	case "launch":
		re, err := regexp.Compile(*lobby)
		if err != nil {
			fmt.Fprintf(stderr, "%s: --lobby: %v\n", tool, err)
			return exitUsage
		}
		return launch(ctx, a, root, *apk, *gameArgs, re, time.Duration(*timeout)*time.Second, stdout, stderr, log)
	case "pull":
		return pull(ctx, a, root, *runDir, stdout, stderr, log)
	case "stop":
		return stopCmd(ctx, a, root, stdout, stderr, log)
	}
	fmt.Fprintf(stderr, "%s: unknown command %q (probe, launch, pull, stop)\n", tool, sub)
	return exitUsage
}

// newRun makes the run folder and opens its events.
func newRun(root, label string, a *adb) (string, error) {
	id := time.Now().UTC().Format(stampLayout) + "-" + label
	dir := filepath.Join(root, id)
	if err := os.MkdirAll(dir, dirPerm); err != nil {
		return "", err
	}
	f, err := os.OpenFile(filepath.Join(dir, eventsName), os.O_CREATE|os.O_APPEND|os.O_WRONLY, filePerm)
	if err != nil {
		return "", err
	}
	a.ev = &events{f: f, run: id}
	return dir, nil
}

// pickDevice resolves the serial: --serial, else the one ready headset.
func pickDevice(ctx context.Context, a *adb, stderr io.Writer) error {
	out, err := a.run(ctx, "devices")
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return err
	}
	serial, err := questrun.PickDevice(questrun.ParseDevices(out), a.serial)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return err
	}
	a.serial = serial
	a.ev.write("device", map[string]any{"serial": serial})
	return nil
}

func probe(ctx context.Context, a *adb, root string, stdout, stderr io.Writer, _ *slog.Logger) int {
	dir, err := newRun(root, "probe", a)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	if pickDevice(ctx, a, stderr) != nil {
		return exitUsage
	}
	for _, prop := range []string{"ro.product.model", "ro.product.device", "ro.build.version.release", "ro.build.version.sdk", "ro.build.fingerprint"} {
		out, _ := a.run(ctx, "shell", "getprop", prop)
		fmt.Fprintf(stdout, "%s=%s\n", prop, strings.TrimSpace(out))
	}
	for name, cmd := range map[string][]string{
		"dumpsys-power.txt": {"shell", "dumpsys", "power"},
		"dumpsys-input.txt": {"shell", "dumpsys", "input"},
		windowName:          {"shell", "dumpsys", "window"},
		"packages.txt":      {"shell", "pm", "list", "packages", "-3"},
		"package-r15.txt":   {"shell", "dumpsys", "package", a.pkg},
	} {
		out, err := a.run(ctx, cmd...)
		if err == nil {
			_ = os.WriteFile(filepath.Join(dir, name), []byte(out), filePerm)
		}
	}
	if err := a.runTo(ctx, filepath.Join(dir, screenName), "exec-out", "screencap", "-p"); err != nil {
		fmt.Fprintf(stderr, "%s: screencap failed: %v\n", tool, err)
	}
	fmt.Fprintln(stdout, dir)
	return exitDone
}

func launch(ctx context.Context, a *adb, root, apk, gameArgs string, lobby *regexp.Regexp, timeout time.Duration, stdout, stderr io.Writer, log *slog.Logger) int {
	dir, err := newRun(root, "launch", a)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	if pickDevice(ctx, a, stderr) != nil {
		return exitUsage
	}
	st := state{RunDir: dir, Serial: a.serial}
	reached := false
	defer func() {
		if reached {
			return
		}
		// Whatever ended the run before the lobby, the game is stopped and the sensor given back.
		restore(context.WithoutCancel(ctx), a, &st)
	}()
	if apk != "" {
		if _, err := a.run(ctx, "install", "-r", apk); err != nil {
			fmt.Fprintf(stderr, "%s: %v\n", tool, err)
			return exitFailed
		}
	}
	st.Overridden = true
	if _, err := a.run(ctx, questrun.BroadcastArgs(questrun.ProxClose)...); err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	_, _ = a.run(ctx, "shell", "am", "force-stop", a.pkg)
	if _, err := a.run(ctx, "logcat", "-c"); err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	lines, stopLogcat, err := streamLogcat(ctx, a, filepath.Join(dir, logcatName))
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	defer stopLogcat()
	if out, err := a.run(ctx, questrun.StartArgs(a.pkg, gameArgs)...); err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	} else {
		a.ev.write("started", map[string]any{"args": gameArgs, "output": tail(out, startTail)})
	}
	deadline := time.NewTimer(timeout)
	defer deadline.Stop()
	for {
		select {
		case <-ctx.Done():
			fmt.Fprintf(stderr, "%s: interrupted\n", tool)
			return exitFailed
		case <-deadline.C:
			a.ev.write("timeout", map[string]any{"seconds": int(timeout / time.Second)})
			evidence(ctx, a, dir)
			fmt.Fprintf(stderr, "%s: the lobby did not appear within %v (evidence in %s)\n", tool, timeout, dir)
			return exitTimeout
		case line, ok := <-lines:
			if !ok {
				fmt.Fprintf(stderr, "%s: %s\n", tool, logcatEnded(ctx))
				return exitFailed
			}
			ev := questrun.Classify(line, a.pkg, lobby)
			switch {
			case ev.Blocked():
				a.ev.write("blocked", map[string]any{"kind": string(ev.Kind), "detail": ev.Detail})
				evidence(ctx, a, dir)
				fmt.Fprintf(stderr, "%s: launch blocked (%s): %s (evidence in %s)\n", tool, ev.Kind, ev.Detail, dir)
				log.Warn("launch_blocked", "kind", string(ev.Kind), "detail", ev.Detail)
				return exitBlocked
			case ev.Kind == questrun.KindLobby:
				a.ev.write("lobby", map[string]any{"line": ev.Detail})
				reached = true
				if err := writeState(root, st); err != nil {
					fmt.Fprintf(stderr, "%s: %v\n", tool, err)
					return exitFailed
				}
				fmt.Fprintln(stdout, dir)
				return exitDone
			}
		}
	}
}

// streamLogcat starts `adb logcat -v epoch`, saves every line to path and sends it on the channel; stop ends the process.
func streamLogcat(ctx context.Context, a *adb, path string) (<-chan string, func(), error) {
	f, err := os.Create(path)
	if err != nil {
		return nil, nil, err
	}
	cctx, cancel := context.WithCancel(ctx)
	cmd := exec.CommandContext(cctx, a.bin, append(a.base(), "logcat", "-v", "epoch")...)
	cmd.WaitDelay = time.Duration(waitDelayS) * time.Second
	pipe, err := cmd.StdoutPipe()
	if err != nil {
		cancel()
		f.Close()
		return nil, nil, err
	}
	if err := cmd.Start(); err != nil {
		cancel()
		f.Close()
		return nil, nil, err
	}
	ch := make(chan string, 1)
	done := make(chan struct{})
	go func() {
		defer close(done)
		defer close(ch)
		sc := bufio.NewScanner(pipe)
		sc.Buffer(make([]byte, 0, scannerBuffer), scannerBuffer)
		for sc.Scan() {
			line := sc.Text()
			_, _ = f.WriteString(line + "\n")
			select {
			case ch <- line:
			case <-cctx.Done():
				return
			}
		}
	}()
	stop := func() {
		cancel()
		<-done
		_ = cmd.Wait()
		_ = f.Close()
	}
	return ch, stop, nil
}

// evidence saves what shows why a launch did not reach the lobby: the screen and the window state.
func evidence(ctx context.Context, a *adb, dir string) {
	c := context.WithoutCancel(ctx)
	if err := a.runTo(c, filepath.Join(dir, screenName), "exec-out", "screencap", "-p"); err != nil {
		a.ev.write("evidence_failed", map[string]any{"what": "screencap", "error": err.Error()})
	}
	if out, err := a.run(c, "shell", "dumpsys", "window"); err == nil {
		_ = os.WriteFile(filepath.Join(dir, windowName), []byte(out), filePerm)
	}
}

// restore stops the game and gives the sensor back, each tried whatever the other did.
func restore(ctx context.Context, a *adb, st *state) {
	_, _ = a.run(ctx, "shell", "am", "force-stop", a.pkg)
	if st.Overridden {
		if _, err := a.run(ctx, questrun.BroadcastArgs(questrun.ProxRestore)...); err == nil {
			st.Overridden = false
		}
	}
}

func writeState(root string, st state) error {
	b, err := json.Marshal(st)
	if err != nil {
		return err
	}
	return os.WriteFile(filepath.Join(root, stateName), b, filePerm)
}

func readState(root string) (state, error) {
	var st state
	b, err := os.ReadFile(filepath.Join(root, stateName))
	if err != nil {
		return st, err
	}
	return st, json.Unmarshal(b, &st)
}

func pull(ctx context.Context, a *adb, root, runDir string, stdout, stderr io.Writer, _ *slog.Logger) int {
	st, stErr := readState(root)
	dir := runDir
	if dir == "" {
		if stErr != nil {
			fmt.Fprintf(stderr, "%s: no current run (%v); pass --run\n", tool, stErr)
			return exitUsage
		}
		dir = st.RunDir
	}
	f, err := os.OpenFile(filepath.Join(dir, eventsName), os.O_CREATE|os.O_APPEND|os.O_WRONLY, filePerm)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitUsage
	}
	a.ev = &events{f: f, run: filepath.Base(dir)}
	if a.serial == "" {
		a.serial = st.Serial
	}
	if pickDevice(ctx, a, stderr) != nil {
		return exitUsage
	}
	pulled := false
	for _, folder := range questrun.RunLogDirs() {
		out, _ := a.run(ctx, "shell", "ls", folder)
		name, ok := questrun.NewestRunLog(out)
		if !ok {
			continue
		}
		dst := filepath.Join(dir, runLogName)
		if _, err := a.run(ctx, "pull", folder+"/"+name, dst); err == nil {
			a.ev.write("pulled", map[string]any{"from": folder + "/" + name, "to": dst})
			fmt.Fprintln(stdout, dst)
			pulled = true
			break
		}
	}
	if out, err := a.run(ctx, "logcat", "-d"); err == nil {
		dst := filepath.Join(dir, "logcat-final.txt")
		_ = os.WriteFile(dst, []byte(out), filePerm)
		fmt.Fprintln(stdout, dst)
	}
	if !pulled {
		fmt.Fprintf(stderr, "%s: no run log (nevr-<timestamp>.jsonl) in %v\n", tool, questrun.RunLogDirs())
		return exitFailed
	}
	return exitDone
}

func stopCmd(ctx context.Context, a *adb, root string, stdout, stderr io.Writer, _ *slog.Logger) int {
	st, _ := readState(root)
	dir := st.RunDir
	if dir == "" {
		dir = root
	}
	f, err := os.OpenFile(filepath.Join(dir, eventsName), os.O_CREATE|os.O_APPEND|os.O_WRONLY, filePerm)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	a.ev = &events{f: f, run: filepath.Base(dir)}
	if a.serial == "" {
		a.serial = st.Serial
	}
	if pickDevice(ctx, a, stderr) != nil {
		return exitUsage
	}
	st.Overridden = true
	restore(ctx, a, &st)
	if st.Overridden {
		fmt.Fprintf(stderr, "%s: the sensor override was not given back\n", tool)
		return exitFailed
	}
	if err := os.Remove(filepath.Join(root, stateName)); err != nil && !errors.Is(err, os.ErrNotExist) {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	fmt.Fprintln(stdout, "stopped; the proximity sensor is back")
	return exitDone
}

// readmeOwner is the user the run folder's README names: the environment's LOGNAME, else USER (the order runroot's READMEs use).
func readmeOwner(getenv func(string) string) string {
	for _, k := range []string{"LOGNAME", "USER"} {
		if v := getenv(k); v != "" {
			return v
		}
	}
	return "the user who ran the tool"
}

// logcatEnded is the line for a logcat stream that closed before the lobby. An interrupt kills the stream along with the rest of
// the launch, so a stream that closes under a cancelled context is the interrupt, not a failure of adb.
func logcatEnded(ctx context.Context) string {
	if ctx.Err() != nil {
		return "interrupted"
	}
	return "logcat ended before the lobby"
}
