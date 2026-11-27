package gameharness

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
)

// Values of the stop step tests.
const (
	wineserverNoServer = 1
	thisGame           = 100
	otherPrefixGame    = 200
	longerPrefixGame   = 300
	notAGame           = 400
	thisGameByName     = 500
	unreadableGame     = 600
	procFileMode       = 0o600
)

// wineserverLine is the stop step's wineserver command for the fixture's copy.
func wineserverLine(f *fixture) string {
	return winePrefixVar + f.cfg.prefixOfCopy() + " wineserver -k"
}

// addProc writes a process into the fixture's proc root: its command line and, unless environ is nil, its environment.
func addProc(t *testing.T, f *fixture, pid int, argv []string, environ []string) {
	t.Helper()
	dir := filepath.Join(f.cfg.ProcRoot, strconv.Itoa(pid))
	write(t, filepath.Join(dir, "cmdline"), strings.Join(argv, "\x00")+"\x00", procFileMode)
	if environ != nil {
		write(t, filepath.Join(dir, "environ"), strings.Join(environ, "\x00")+"\x00", procFileMode)
	}
}

// withOrder makes the run's events and the fake processes' waits, signals and starts land in one list, in the order they happen.
func withOrder(f *fixture) *[]string {
	order := &[]string{}
	f.runner.order = order
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Command == "" {
			*order = append(*order, "event "+e.Step+" "+e.Phase)
		} else if e.Phase == PhaseStart {
			*order = append(*order, "command "+e.Command)
		}
		return nil
	}
	return order
}

func indexOf(list []string, prefix string) int {
	for i, s := range list {
		if strings.HasPrefix(s, prefix) {
			return i
		}
	}
	return -1
}

func stopResult(t *testing.T, res Result) StepResult {
	t.Helper()
	s := res.Steps[stopStep]
	if s.Name != stopStepName {
		t.Fatalf("step %d is %q, not the stop step", stopStep, s.Name)
	}
	return s
}

func durations(ds ...time.Duration) string { return fmt.Sprint(ds) }

func TestTheLauncherIsStartedAndNotWaitedForBeforeTheScenarioStep(t *testing.T) {
	f := newFixture(t)
	order := withOrder(f)
	gameWrites(f, "old\n", readyMarker+"\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: ready\n    wait_log: {pattern: '"+readyMarker+"'}\n")
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	start, scenario, stop := indexOf(*order, "start systemd-run"), indexOf(*order, "event scenario start"), indexOf(*order, "event stop the game start")
	wait := indexOf(*order, "wait systemd-run")
	if start < 0 || scenario < start || wait < stop || stop < scenario {
		t.Fatalf("start %d scenario %d stop %d first launcher wait %d: %v", start, scenario, stop, wait, *order)
	}
	started := false
	for _, e := range f.events {
		if e.Phase == PhaseEnd && strings.Contains(e.Command, "systemd-run") && e.Detail == fmt.Sprintf("started pid %d", f.runner.launcher().pid) {
			started = true
		}
	}
	if !started {
		t.Errorf("the launcher's start is not recorded with its pid: %+v", f.events)
	}
	if got := fmt.Sprint(f.runner.launcher().waits); got != durations(launcherExitWait) {
		t.Errorf("the launcher's waits %s, want only the stop step's", got)
	}
	if ws := indexOf(*order, "command "+wineserverLine(f)); ws < stop || ws > wait {
		t.Errorf("wineserver -k at %d is not between the stop step's start %d and the launcher's wait %d: %v", ws, stop, wait, *order)
	}
}

func TestALauncherThatExitsByItselfEndsTheStopWithoutASignal(t *testing.T) {
	f := newFixture(t)
	f.runner.wineserverExit = wineserverNoServer // no server left to end is not a failure
	res := f.execute()
	l := f.runner.launcher()
	if s := stopResult(t, res); !s.OK || res.Verdict != VerdictGreen || len(l.signals) != 0 || fmt.Sprint(l.waits) != durations(launcherExitWait) {
		t.Fatalf("stop %+v waits %v signals %v", s, l.waits, l.signals)
	}
}

func TestALauncherThatOutlivesTheWaitGetsSIGTERMThenSIGKILLAfterTermWait(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{} // never exits by itself and lives through SIGTERM
	res := f.execute()
	l := f.runner.launcher()
	if fmt.Sprint(l.signals) != fmt.Sprint([]os.Signal{syscall.SIGTERM, syscall.SIGKILL}) || fmt.Sprint(l.waits) != durations(launcherExitWait, termWait, termWait) {
		t.Fatalf("waits %v signals %v", l.waits, l.signals)
	}
	s := stopResult(t, res)
	if !s.OK || !strings.Contains(strings.Join(s.Commands, ","), fmt.Sprintf("kill -TERM -%d,kill -KILL -%d", l.pid, l.pid)) {
		t.Errorf("stop %+v", s)
	}
}

func TestALauncherThatSIGTERMEndsGetsNoSIGKILL(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{diesOn: syscall.SIGTERM}
	f.execute()
	l := f.runner.launcher()
	if fmt.Sprint(l.signals) != fmt.Sprint([]os.Signal{syscall.SIGTERM}) || fmt.Sprint(l.waits) != durations(launcherExitWait, termWait) {
		t.Fatalf("waits %v signals %v", l.waits, l.signals)
	}
}

func TestALauncherThatOutlivesSIGKILLFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{unkillable: true}
	res := f.execute()
	if res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "did not exit after SIGKILL") {
		t.Fatalf("%q: %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestTheStopStepRunsAfterAFailedScenario(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "old\n", "nothing\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: absent\n    expect_log: {pattern: '"+noSuchLine+"', timeout: 0}\n")
	res := f.execute()
	s := stopResult(t, res)
	if res.FailedStep != scenarioStepName || s.Skipped || !s.OK || len(f.runner.launcher().waits) < 1+1 {
		t.Fatalf("failed %q stop %+v launcher waits %v", res.FailedStep, s, f.runner.launcher().waits)
	}
}

func TestTheWineServerOfThisCopysPrefixIsToldToEndAndRecorded(t *testing.T) {
	f := newFixture(t)
	if want := filepath.Join(f.cfg.CopyRoot(), "echovr", ".wineprefix"); f.cfg.prefixOfCopy() != want {
		t.Fatalf("the copy's prefix is %q, want %q, the WINEPREFIX launch-client.sh sets from NEVR_GAME_ROOT", f.cfg.prefixOfCopy(), want)
	}
	res := f.execute()
	if s := stopResult(t, res); strings.Join(s.Commands, ",") != wineserverLine(f) {
		t.Errorf("stop commands %v", s.Commands)
	}
	count := 0
	for _, e := range f.events {
		if e.Step == stopStepName && e.Command == wineserverLine(f) {
			count++
		}
	}
	if count != 1+1 {
		t.Errorf("wineserver -k has %d events, want its start and its end: %+v", count, f.events)
	}
}

func TestAWineServerThatCannotRunFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.runner.errOn = "wineserver"
	if res := f.execute(); res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "wineserver -k could not run") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestOnlyTheGamesWhoseWineprefixIsThisCopysAreKilled(t *testing.T) {
	f := newFixture(t)
	mine := winePrefixVar + f.cfg.prefixOfCopy()
	game := []string{"/usr/bin/wine", "echovr.exe", "-windowed"}
	addProc(t, f, thisGame, game, []string{"A=1", mine})
	addProc(t, f, otherPrefixGame, game, []string{winePrefixVar + filepath.Join(f.work, "other-copy/echovr/.wineprefix")})
	addProc(t, f, longerPrefixGame, game, []string{mine + "/sub"})
	addProc(t, f, notAGame, []string{"grep", "echovr.exe"}, []string{mine})
	addProc(t, f, thisGameByName, []string{`C:\echovr\bin\win10\echovr.exe`}, []string{mine})
	addProc(t, f, unreadableGame, game, nil)
	self := filepath.Join(f.cfg.ProcRoot, "self") // a name that is not a pid is not a process, whatever it holds
	write(t, filepath.Join(self, "cmdline"), strings.Join(game, "\x00")+"\x00", procFileMode)
	write(t, filepath.Join(self, "environ"), mine+"\x00", procFileMode)
	res := f.execute()
	want := []string{fmt.Sprintf("%d KILL", thisGame), fmt.Sprintf("%d KILL", thisGameByName)}
	if fmt.Sprint(f.killed) != fmt.Sprint(want) || !stopResult(t, res).OK {
		t.Fatalf("killed %v, want %v; stop %+v", f.killed, want, stopResult(t, res))
	}
	if !strings.Contains(strings.Join(stopResult(t, res).Commands, ","), fmt.Sprintf("kill -KILL %d", thisGame)) {
		t.Errorf("the kill is not recorded: %v", stopResult(t, res).Commands)
	}
}

func TestNothingIsKilledAndNoWineServerEndedWhenTheLauncherNeverStarted(t *testing.T) {
	f := newFixture(t)
	addProc(t, f, thisGame, []string{"wine", "echovr.exe"}, []string{winePrefixVar + f.cfg.prefixOfCopy()})
	f.runner.errOn = "systemd-run"
	res := f.execute()
	if len(f.killed) != 0 || len(stopResult(t, res).Commands) != 0 {
		t.Fatalf("killed %v stop %+v", f.killed, stopResult(t, res))
	}
	for _, c := range f.runner.cmds {
		if c.Name == "wineserver" {
			t.Errorf("wineserver -k ran for a launcher that never started: %v", c)
		}
	}
}

func TestAGameGoneBeforeItsKillIsNotAFailureAndAnotherKillErrorIs(t *testing.T) {
	f := newFixture(t)
	addProc(t, f, thisGame, []string{"wine", "echovr.exe"}, []string{winePrefixVar + f.cfg.prefixOfCopy()})
	f.cfg.Kill = func(int, syscall.Signal) error { return syscall.ESRCH }
	if res := f.execute(); !stopResult(t, res).OK {
		t.Fatalf("a game that was gone failed the stop: %+v", stopResult(t, res))
	}
	g := newFixture(t)
	addProc(t, g, thisGame, []string{"wine", "echovr.exe"}, []string{winePrefixVar + g.cfg.prefixOfCopy()})
	g.cfg.Kill = func(int, syscall.Signal) error { return syscall.EPERM }
	if res := g.execute(); res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "killing this copy's game") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestAProcRootThatCannotBeListedFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.cfg.ProcRoot = filepath.Join(f.work, "no-proc")
	if res := f.execute(); res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "listing this copy's games") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestASignalThatFindsTheGroupGoneAfterTheProcessExitedCountsAsDelivered(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{goneAtSignal: true, signalErr: syscall.ESRCH}
	res := f.execute()
	if s := stopResult(t, res); !s.OK || fmt.Sprint(f.runner.launcher().signals) != fmt.Sprint([]os.Signal{syscall.SIGTERM}) {
		t.Fatalf("stop %+v signals %v", s, f.runner.launcher().signals)
	}
	g := newFixture(t)
	g.runner.launcherProc = &fakeProc{signalErr: syscall.ESRCH} // no group, and the process has not exited: a failure
	if res := g.execute(); res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "the launcher: "+syscall.ESRCH.Error()) {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestTheLaunchersOutputGoesToLauncherLogInTheRunDirectory(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		inner(c)
		return launcherFailed, "ERROR: the login never came\n"
	}
	res := f.execute()
	logPath := filepath.Join(f.cfg.RunDir, launcherLogName)
	if b, err := os.ReadFile(logPath); err != nil || !strings.HasPrefix(string(b), "ERROR: the login never came\n") || res.LauncherLog != logPath {
		t.Fatalf("%s: %q %v; result names %q", logPath, b, err, res.LauncherLog)
	}
	if !strings.HasSuffix(f.cfg.ScopeCommand().String(), " >"+logPath+" 2>&1") {
		t.Errorf("the record does not say where the launcher's output went: %s", f.cfg.ScopeCommand().String())
	}
	f.cfg.RunAs = "nevr-build"
	if f.cfg.ScopeCommand().Output != logPath {
		t.Errorf("the sudo form's output is %q", f.cfg.ScopeCommand().Output)
	}
}

func TestTheDisplayServerThisRunStartedIsStoppedAndNoOtherIs(t *testing.T) {
	f := newFixture(t)
	f.runner.pgrepExit = 1
	f.execute()
	x := f.runner.procs[0]
	if x.name != "Xvfb" || fmt.Sprint(x.signals) != fmt.Sprint([]os.Signal{syscall.SIGTERM}) || fmt.Sprint(x.waits) != durations(termWait) {
		t.Fatalf("Xvfb %+v", x)
	}
	g := newFixture(t)
	g.execute()
	for _, p := range g.runner.procs {
		if p.name == "Xvfb" {
			t.Errorf("a display server this run did not start was touched: %+v", p)
		}
	}
}

func TestASignalThatCannotBeSentFailsTheStopAndIsRecorded(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{signalErr: errors.New("no such process group")}
	res := f.execute()
	if res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "no such process group") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
	recorded := false
	for _, e := range f.events {
		if e.Step == stopStepName && e.Phase == PhaseEnd && strings.HasPrefix(e.Command, "kill -TERM") && e.Err == "no such process group" {
			recorded = true
		}
	}
	if !recorded {
		t.Errorf("the failed signal is not in the record: %+v", f.events)
	}
	if strings.Join(stopResult(t, res).Commands, ",") != wineserverLine(f)+","+fmt.Sprintf("kill -TERM -%d", f.runner.launcher().pid) {
		t.Errorf("stop commands %v", stopResult(t, res).Commands)
	}
}

func TestAWaitThatFailsFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{waitErr: errors.New("wait broke")}
	res := f.execute()
	if res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "waiting for the launcher: wait broke") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestAWaitAfterASignalThatFailsFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{waitErrLate: errors.New("wait broke")}
	res := f.execute()
	if res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "waiting for the launcher: wait broke") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
}

func TestALauncherThatCannotStartFailsTheScopeStepAndIsNotStopped(t *testing.T) {
	f := newFixture(t)
	f.runner.errOn = "systemd-run"
	res := f.execute()
	if res.FailedStep != "scope and display" || len(f.runner.procs) != 0 {
		t.Fatalf("%q procs %v", res.FailedStep, f.runner.procs)
	}
	recorded := false
	for _, e := range f.events {
		if e.Phase == PhaseEnd && strings.Contains(e.Command, "systemd-run") && e.Err == "could not start systemd-run" && e.Detail == "" {
			recorded = true
		}
	}
	if !recorded {
		t.Errorf("the failed start is not recorded with its error: %+v", f.events)
	}
	if s := stopResult(t, res); !s.OK || len(s.Commands) != 0 {
		t.Errorf("the stop step after a launcher that never started: %+v", s)
	}
}

func TestTheConsoleIsThePathTheLauncherPrintedAndAFileBesideItIsNeverRead(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "marker of another run\n", readyMarker+"\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: mine\n    expect_log: {pattern: '"+readyMarker+"', timeout: 0}\n"+
		"  - name: other\n    expect_log: {pattern: 'marker of another run', timeout: 0}\n")
	res := f.execute()
	if res.ConsoleLog != f.console || res.Outcomes[0].Result != StepPass || res.Outcomes[1].Result != StepFail {
		t.Fatalf("console %q outcomes %+v", res.ConsoleLog, res.Outcomes)
	}
}

func TestAConsoleLinePrintedLateIsFoundByThePoll(t *testing.T) {
	f := newFixture(t)
	line := f.runner.consoleLine
	f.runner.consoleLine = ""
	sleep := f.cfg.Clock.Sleep
	f.cfg.Clock.Sleep = func(d time.Duration) {
		sleep(d)
		if len(f.sleeps) == 1+1 {
			out, err := os.OpenFile(f.cfg.launcherLog(), os.O_WRONLY|os.O_APPEND, testFileMode)
			if err != nil {
				t.Fatal(err)
			}
			fmt.Fprint(out, line)
			out.Close()
		}
	}
	res := f.execute()
	if res.ConsoleLog != f.console || res.FailedStep != "" || fmt.Sprint(f.sleeps) != durations(consolePollInterval, consolePollInterval) {
		t.Fatalf("console %q failed %q sleeps %v", res.ConsoleLog, res.FailedStep, f.sleeps)
	}
}

func TestALauncherThatExitsBeforeItsConsoleLineFailsTheScopeStepWithItsExitCode(t *testing.T) {
	f := newFixture(t)
	f.runner.consoleLine = ""
	f.runner.launcherProc = &fakeProc{exited: true}
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) { inner(c); return launcherFailed, "" } // the exit code the launcher left
	res := f.execute()
	e := res.Steps[scopeStep].Error
	if res.FailedStep != "scope and display" || !strings.Contains(e, "exit 3") || !strings.Contains(e, f.cfg.launcherLog()) || len(f.sleeps) != 0 {
		t.Fatalf("failed %q: %q sleeps %v", res.FailedStep, e, f.sleeps)
	}
	if s := stopResult(t, res); s.Skipped || len(s.Commands) == 0 {
		t.Errorf("the stop step did not run after an early exit: %+v", s)
	}
}

func TestNoConsoleLineWithinItsWaitFailsTheScopeStepNamingLauncherLog(t *testing.T) {
	f := newFixture(t)
	f.runner.consoleLine = ""
	res := f.execute()
	e := res.Steps[scopeStep].Error
	if res.FailedStep != "scope and display" || !strings.Contains(e, "no console log line within "+consoleLineWait.String()) || !strings.Contains(e, f.cfg.launcherLog()) {
		t.Fatalf("failed %q: %q", res.FailedStep, e)
	}
	total := time.Duration(0)
	for _, d := range f.sleeps {
		if d != consolePollInterval {
			t.Fatalf("a poll slept %s", d)
		}
		total += d
	}
	if total < consoleLineWait || total > consoleLineWait+consolePollInterval {
		t.Errorf("the poll slept %s in all, want %s", total, consoleLineWait)
	}
}

func TestALauncherWaitThatFailsWhileReadingItsConsoleLineFailsTheScopeStep(t *testing.T) {
	f := newFixture(t)
	f.runner.consoleLine = ""
	f.runner.launcherProc = &fakeProc{waitErr: errors.New("wait broke")}
	if res := f.execute(); res.FailedStep != "scope and display" || !strings.Contains(res.Steps[scopeStep].Error, "waiting for the launcher: wait broke") {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps[scopeStep])
	}
}

// pythonConsoleWait is run_scenario.py's wait for the console line (deadline = time.monotonic() + 30).
const pythonConsoleWait = 30 * time.Second

func TestTheConsoleLineWaitIsRunScenariosAndOnlyTheLaunchersOwnLineCounts(t *testing.T) {
	if consoleLineWait != pythonConsoleWait {
		t.Fatalf("consoleLineWait %s, want %s", consoleLineWait, pythonConsoleWait)
	}
	f := newFixture(t)
	f.runner.consoleLine = "note: Console log: /decoy\n" + f.runner.consoleLine
	if res := f.execute(); res.ConsoleLog != f.console {
		t.Fatalf("console %q, want %q", res.ConsoleLog, f.console)
	}
}

func TestTheScenarioWaitsOnTheRunsClock(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "old\n", "nothing\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: absent\n    expect_log: {pattern: '"+noSuchLine+"', timeout: 1}\n")
	f.execute()
	polls := 0
	for _, d := range f.sleeps {
		if d == fatalPollInterval {
			polls++
		}
	}
	if polls == 0 {
		t.Fatalf("the scenario's waits did not use the run's clock: %v", f.sleeps)
	}
}

func TestAConfigWithoutAClockRunsOnTheSystemClock(t *testing.T) {
	f := newFixture(t)
	f.cfg.Clock = Clock{}
	if res := f.execute(); res.Verdict != VerdictGreen {
		t.Fatalf("%q %+v", res.FailedStep, res.Steps)
	}
}
