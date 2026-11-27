package gameharness

import (
	"bufio"
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// Values of the scenario step tests.
const (
	scenarioStep   = 5
	twoOutcomes    = 2
	olderBy        = time.Hour
	closeWait      = 2 * time.Second
	readyMarker    = "lobby ready marker"
	gameUser       = "u"
	noSuchLine     = "this line never appears"
	stoppedLogLine = `{"tag":"NEVR.HOST","event":"game_stop","reason":"runtime_absent"}`
	stopTagLogLine = `{"tag":"NEVR.STOP","event":"stop","stopped":true}`
	recordFull     = "record full"
)

// logDirOf is the copy's nevr root logs folder of the fixture's Wine user.
func logDirOf(f *fixture) string {
	return filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users", gameUser, "AppData/Local/nevr/echovr/logs")
}

// scenarioOf parses an inline scenario.
func scenarioOf(t *testing.T, src string) *Scenario {
	t.Helper()
	sc, err := ParseScenario(src)
	if err != nil {
		t.Fatal(err)
	}
	return &sc
}

// partyServer is a control endpoint on loopback that answers every state command with a joinable party, and closes closed when
// the harness closes its end.
func partyServer(t *testing.T) (port int, closed chan struct{}) {
	t.Helper()
	closed = make(chan struct{})
	port = serveOnce(t, func(c net.Conn) {
		r := bufio.NewReader(c)
		for {
			if _, err := r.ReadBytes('\n'); err != nil {
				close(closed)
				return
			}
			fmt.Fprintln(c, `{"ok":true,"party":{"joinable":true,"id":9}}`)
		}
	})
	return port, closed
}

// gameWrites makes the fixture's launcher leave the given main logs: an older file first, then the newest, both in the copy.
func gameWrites(f *fixture, older, newest string) {
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		exit, out := inner(c)
		dir := logDirOf(f)
		write(f.t, filepath.Join(dir, "nevr-1.jsonl"), older, testFileMode)
		old := time.Now().Add(-olderBy)
		if err := os.Chtimes(filepath.Join(dir, "nevr-1.jsonl"), old, old); err != nil {
			f.t.Fatal(err)
		}
		write(f.t, filepath.Join(dir, "nevr-2.jsonl"), newest, testFileMode)
		return exit, out
	}
}

func TestAScenarioRunsAgainstTheCopysNewestMainLogAndItsEndpointAndTheOutcomesAreInTheResult(t *testing.T) {
	f := newFixture(t)
	port, closed := partyServer(t)
	gameWrites(f, "old log, no marker\n", fmt.Sprintf("%s\n[NEVR.SCENARIO] control listening on 127.0.0.1:%d\n", readyMarker, port))
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: ready\n    wait_log: {pattern: '"+readyMarker+"'}\n"+
		"  - name: party\n    state_until: {party_joinable: true, timeout: 5}\n")
	res := f.execute()
	if res.Verdict != VerdictGreen || res.FailedStep != "" {
		t.Fatalf("verdict %q failed %q: %+v", res.Verdict, res.FailedStep, res.Steps)
	}
	if len(res.Outcomes) != twoOutcomes || res.Outcomes[0].Result != StepPass || res.Outcomes[1].Result != StepPass {
		t.Fatalf("outcomes %+v", res.Outcomes)
	}
	if res.Outcomes[0].Detail != readyMarker {
		t.Errorf("the wait did not read the newest main log: %+v", res.Outcomes[0])
	}
	s := res.Steps[scenarioStep]
	if s.Name != scenarioStepName || !s.OK || len(s.Commands) != 0 {
		t.Errorf("the scenario step %+v, want OK and no command of its own", s)
	}
	if l := f.runner.launcher(); l == nil || len(l.waits) == 0 || l.waits[0] != 0 {
		t.Errorf("the scenario did not ask the launcher whether the game runs: %+v", l)
	}
	sawCommand := false
	for _, e := range f.events {
		if e.Step == scenarioStepName && strings.Contains(e.Command, `"op":"state"`) {
			sawCommand = true
		}
	}
	if !sawCommand {
		t.Errorf("the endpoint's command is not in the run record under the scenario step: %+v", f.events)
	}
	select {
	case <-closed:
	case <-time.After(closeWait):
		t.Error("the run did not close the control endpoint it dialed")
	}
}

func TestAScenarioStepWhoseEvidenceIsAbsentEndsTheRunRedAtTheScenarioStepAndTheRecordStillRuns(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "old\n", "nothing the scenario wants\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: wanted line\n    expect_log: {pattern: '"+noSuchLine+"', timeout: 0}\n"+
		"  - name: later\n    expect_log: {pattern: x, timeout: 0}\n")
	res := f.execute()
	if res.Verdict != VerdictRed || res.FailedStep != scenarioStepName {
		t.Fatalf("verdict %q failed %q", res.Verdict, res.FailedStep)
	}
	if !strings.Contains(res.Steps[scenarioStep].Error, `"wanted line"`) || !strings.Contains(res.Steps[scenarioStep].Error, noSuchLine) {
		t.Errorf("the error does not name the failed step and its detail: %q", res.Steps[scenarioStep].Error)
	}
	if len(res.Outcomes) != twoOutcomes || res.Outcomes[0].Result != StepFail || res.Outcomes[1].Result != StepSkip {
		t.Errorf("outcomes %+v", res.Outcomes)
	}
	for _, s := range res.Steps[scenarioStep+1:] {
		if s.Skipped || !s.OK {
			t.Errorf("%s did not run after a red scenario: %+v", s.Name, s)
		}
	}
}

func TestARunWithoutAScenarioHasAScenarioStepThatDoesNothing(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	s := res.Steps[scenarioStep]
	if len(res.Steps) != stepCount || s.Name != scenarioStepName || !s.OK || len(s.Commands) != 0 || res.Outcomes != nil {
		t.Fatalf("step %+v outcomes %+v", s, res.Outcomes)
	}
}

func TestAScenarioWaitEndsWhenTheGameIsGone(t *testing.T) {
	f := newFixture(t)
	f.runner.launcherProc = &fakeProc{exited: true} // the launcher has exited: the game it ran is gone
	gameWrites(f, "old\n", "the game wrote and left\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: forever\n    wait_log: {pattern: '"+noSuchLine+"'}\n")
	res := f.execute()
	if res.FailedStep != scenarioStepName || !strings.Contains(res.Outcomes[0].Detail, "the game exited") {
		t.Fatalf("failed %q outcomes %+v", res.FailedStep, res.Outcomes)
	}
}

func TestAScenarioWaitEndsWhenTheHostStoppedTheGame(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "old\n", stoppedLogLine+"\n")
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: forever\n    wait_log: {pattern: '"+noSuchLine+"'}\n")
	res := f.execute()
	if res.FailedStep != scenarioStepName || !strings.Contains(res.Outcomes[0].Detail, hostStopped) {
		t.Fatalf("failed %q outcomes %+v", res.FailedStep, res.Outcomes)
	}
}

func TestAnEndpointCommandWhoseRecordCannotBeWrittenEndsTheRunRedAtTheScenarioStep(t *testing.T) {
	f := newFixture(t)
	port, _ := partyServer(t)
	gameWrites(f, "old\n", fmt.Sprintf("[NEVR.SCENARIO] control listening on 127.0.0.1:%d\n", port))
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: party\n    state_until: {party_joinable: true, timeout: 5}\n")
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if strings.HasPrefix(e.Command, "{") {
			return errors.New(recordFull)
		}
		return nil
	}
	res := f.execute()
	if res.FailedStep != scenarioStepName || res.RecordError != recordFull || res.Outcomes[0].Result != StepFail {
		t.Fatalf("failed %q record error %q outcomes %+v", res.FailedStep, res.RecordError, res.Outcomes)
	}
}

func TestHostHaltedNamesAStopLineOrAGameStopRecordAndNothingElse(t *testing.T) {
	for text, want := range map[string]string{stoppedLogLine: hostStopped, stopTagLogLine: hostStopped, `{"tag":"NEVR.HOST","event":"attach"}`: ""} {
		if got := hostHalted(&fakeConsole{text: text})(); got != want {
			t.Errorf("%s: %q, want %q", text, got, want)
		}
	}
}

func TestLatestLogConsoleReadsTheNewestMainLogAndIsEmptyWithoutOne(t *testing.T) {
	dir := t.TempDir()
	c := LatestLogConsole{Dir: filepath.Join(dir, "*")}
	if got := c.Text(); got != "" {
		t.Fatalf("no log yet: %q", got)
	}
	write(t, filepath.Join(dir, "a", "nevr-1.jsonl"), "first", testFileMode)
	old := time.Now().Add(-olderBy)
	if err := os.Chtimes(filepath.Join(dir, "a", "nevr-1.jsonl"), old, old); err != nil {
		t.Fatal(err)
	}
	write(t, filepath.Join(dir, "b", "nevr-2.jsonl"), "second", testFileMode)
	write(t, filepath.Join(dir, "b", "other.jsonl"), "not a main log", testFileMode)
	if err := os.Mkdir(filepath.Join(dir, "b", "nevr-9.jsonl"), testDirMode); err != nil {
		t.Fatal(err)
	}
	if got := c.Text(); got != "second" {
		t.Fatalf("got %q, want the newest main log", got)
	}
}

func TestLatestLogConsoleTakesTheLaterNameWhenTwoMainLogsHaveOneTime(t *testing.T) {
	dir := t.TempDir()
	at := time.Now().Add(-olderBy)
	for _, name := range []string{"nevr-20300101T000002Z.jsonl", "nevr-20300101T000001Z.jsonl"} {
		write(t, filepath.Join(dir, name), name, testFileMode)
		if err := os.Chtimes(filepath.Join(dir, name), at, at); err != nil {
			t.Fatal(err)
		}
	}
	if got := (LatestLogConsole{Dir: dir}).Text(); got != "nevr-20300101T000002Z.jsonl" {
		t.Fatalf("got %q", got)
	}
}

func TestAControlEndpointThatCannotBeReachedFailsTheScenarioStepWithoutAPanic(t *testing.T) {
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	port := l.Addr().(*net.TCPAddr).Port
	l.Close()
	f := newFixture(t)
	gameWrites(f, "old\n", fmt.Sprintf("[NEVR.SCENARIO] control listening on 127.0.0.1:%d\n", port))
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: party\n    state_until: {party_joinable: true, timeout: 5}\n")
	res := f.execute()
	if e := res.Steps[scenarioStep].Error; res.FailedStep != scenarioStepName || !strings.Contains(e, "cannot connect") || strings.Contains(e, "panicked") {
		t.Fatalf("failed %q: %q", res.FailedStep, e)
	}
}
