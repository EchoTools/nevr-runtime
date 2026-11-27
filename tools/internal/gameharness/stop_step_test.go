package gameharness

import (
	"errors"
	"fmt"
	"os"
	"strings"
	"syscall"
	"testing"
	"time"
)

// Values of the stop step tests.
const (
	pkillFailed = 2
	pkillLine   = "pkill -9 -f echovr.exe"
)

// withOrder makes the run's events and the fake processes' waits, signals and starts land in one list, in the order they happen.
func withOrder(f *fixture) *[]string {
	order := &[]string{}
	f.runner.order = order
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Command == "" {
			*order = append(*order, "event "+e.Step+" "+e.Phase)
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
}

func TestALauncherThatExitsByItselfEndsTheStopWithoutASignal(t *testing.T) {
	f := newFixture(t)
	f.runner.pkillExit = pkillNoMatch // nothing left to kill is not a failure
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

func TestThePkillIsRecordedOnTheStopStep(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	if s := stopResult(t, res); strings.Join(s.Commands, ",") != pkillLine {
		t.Errorf("stop commands %v", s.Commands)
	}
	count := 0
	for _, e := range f.events {
		if e.Step == stopStepName && e.Command == pkillLine {
			count++
		}
	}
	if count != 1+1 {
		t.Errorf("the pkill has %d events, want its start and its end: %+v", count, f.events)
	}
}

func TestAPkillThatFailsFailsTheStop(t *testing.T) {
	f := newFixture(t)
	f.runner.pkillExit = pkillFailed
	res := f.execute()
	if res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "pkill exit 2") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
	}
	g := newFixture(t)
	g.runner.errOn = "pkill"
	if res := g.execute(); res.FailedStep != stopStepName || !strings.Contains(stopResult(t, res).Error, "pkill could not run") {
		t.Fatalf("%q %+v", res.FailedStep, stopResult(t, res))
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
	if strings.Join(stopResult(t, res).Commands, ",") != fmt.Sprintf("kill -TERM -%d,%s", f.runner.launcher().pid, pkillLine) {
		t.Errorf("the pkill did not run after the failed signal: %v", stopResult(t, res).Commands)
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
	if s := stopResult(t, res); !s.OK || strings.Join(s.Commands, ",") != pkillLine {
		t.Errorf("the stop step after a launcher that never started: %+v", s)
	}
}
