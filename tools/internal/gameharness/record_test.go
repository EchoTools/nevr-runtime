package gameharness

import (
	"encoding/json"
	"errors"
	"os"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

// readRecords parses the run record's lines.
func readRecords(t *testing.T, path string) []map[string]any {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var out []map[string]any
	for _, ln := range strings.Split(strings.TrimSpace(string(data)), "\n") {
		var m map[string]any
		if err := json.Unmarshal([]byte(ln), &m); err != nil {
			t.Fatalf("a record line does not parse: %v\n%s", err, ln)
		}
		out = append(out, m)
	}
	return out
}

func TestTheRecordPathIsUnderTheWorkRootsHarnessState(t *testing.T) {
	if got, want := RecordPath("/w"), "/w/game-harness/state/nevr-runtime/game-harness.jsonl"; got != want {
		t.Fatalf("RecordPath = %q, want %q", got, want)
	}
}

func TestARunWritesOneRecordPerEventWithItsFieldsAndAFailureAtWarn(t *testing.T) {
	f := newFixture(t)
	rec, err := OpenRecord(f.work)
	if err != nil {
		t.Fatal(err)
	}
	f.cfg.Log = EventLogger(rec)
	f.runner.events = nil
	f.runner.runCopy = func(Cmd) (int, string) { return runCopyFailed, "refused\n" }
	res := f.execute()
	if err := rec.Close(); err != nil {
		t.Fatal(err)
	}
	if res.FailedStep != "prefix" || res.RecordError != "" {
		t.Fatalf("%+v", res)
	}
	records := readRecords(t, RecordPath(f.work))
	var sawCommand, sawWarn bool
	for _, r := range records {
		for _, k := range []string{"ts", "level", "event", "tool", "run", "step", "phase"} {
			if _, ok := r[k]; !ok {
				t.Fatalf("a record lacks %q: %v", k, r)
			}
		}
		if r["tool"] != "game-harness" {
			t.Errorf("tool = %v", r["tool"])
		}
		if r["event"] == "command" && strings.Contains(r["command"].(string), "run-copy") && r["phase"] == PhaseEnd && r["detail"] == "exit 1" {
			sawCommand = true
		}
		if r["level"] == "warn" && r["step"] == "prefix" && strings.Contains(r["error"].(string), "run-copy exit 1") {
			sawWarn = true
		}
	}
	if !sawCommand || !sawWarn {
		t.Errorf("command record %v, warn record %v in %d records", sawCommand, sawWarn, len(records))
	}
}

// unwritable opens a record whose file refuses every write (the kernel's /dev/full).
func unwritable(t *testing.T) *runlog.Log {
	t.Helper()
	rec, err := runlog.OpenAt("/dev/full")
	if err != nil {
		t.Fatal(err)
	}
	return rec
}

func TestARecordThatCannotBeWrittenEndsTheRunRedAtTheStepAndTheSignInStillGoesBack(t *testing.T) {
	f := newFixture(t)
	f.cfg.Log = EventLogger(unwritable(t))
	res := f.execute()
	if res.Verdict != VerdictRed || res.RecordError == "" {
		t.Fatalf("%+v", res)
	}
	if res.FailedStep != "source" || !res.Steps[0].Skipped || !strings.Contains(res.Steps[0].Error, "run record") {
		t.Errorf("the failure is at %q, step 0 %+v", res.FailedStep, res.Steps[0])
	}
	for _, s := range res.Steps[1:] {
		if s.Name != "end" && s.OK {
			t.Errorf("step %s ran after the record failed", s.Name)
		}
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in changed to %q", b)
	}
}

func TestARecordThatFailsMidRunStopsTheLaterStepsButWritesTheSignInBack(t *testing.T) {
	f := newFixture(t)
	calls := 0
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Step == "sign-in in" && e.Phase == PhaseEnd {
			calls++
			return errors.New("disk full")
		}
		return nil
	}
	res := f.execute()
	if res.Verdict != VerdictRed || res.FailedStep != "sign-in in" || res.RecordError != "disk full" || calls != 1 {
		t.Fatalf("%+v calls %d", res, calls)
	}
	skipped := map[string]bool{}
	for _, s := range res.Steps {
		skipped[s.Name] = s.Skipped
	}
	if !skipped["scope and display"] {
		t.Error("the game was started after the record failed")
	}
	if skipped["sign-in out"] || skipped["record"] {
		t.Error("the steps that put things back were skipped")
	}
	if len(f.runner.cmds) > 1 {
		for _, c := range f.runner.cmds {
			if c.Name == "systemd-run" {
				t.Errorf("the scope command ran: %v", c)
			}
		}
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in is %q after the per-run copy went back", b)
	}
}

type fakeEndpoint struct {
	sent   []map[string]any
	reply  map[string]any
	err    error
	events *[]Event
	t      *testing.T
}

func (e *fakeEndpoint) Send(c map[string]any) (map[string]any, error) {
	if last := (*e.events)[len(*e.events)-1]; last.Phase != PhaseStart || !strings.Contains(last.Command, `"op":"state"`) {
		e.t.Errorf("a command reached the endpoint with no record of it first: %+v", last)
	}
	e.sent = append(e.sent, c)
	return e.reply, e.err
}

func TestACommandIsRecordedBeforeItIsSentAndItsReplyAfter(t *testing.T) {
	var events []Event
	ep := &fakeEndpoint{reply: map[string]any{"ok": true}, events: &events, t: t}
	r := RecordedEndpoint{Inner: ep, Log: func(e Event) error { events = append(events, e); return nil }}
	reply, err := r.Send(map[string]any{"op": "state"})
	if err != nil || reply["ok"] != true || len(ep.sent) != 1 {
		t.Fatalf("reply %v err %v sent %v", reply, err, ep.sent)
	}
	if len(events) != twoEvents || events[0].Phase != PhaseStart || events[1].Phase != PhaseEnd ||
		events[0].Command != `{"op":"state"}` || events[1].Detail != `{"ok":true}` || events[1].Step != "endpoint" {
		t.Fatalf("events = %+v", events)
	}
}

func TestACommandWhoseRecordCannotBeWrittenIsNotSent(t *testing.T) {
	var events []Event
	ep := &fakeEndpoint{events: &events, t: t}
	r := RecordedEndpoint{Inner: ep, Log: func(Event) error { return errors.New("no space") }}
	if _, err := r.Send(map[string]any{"op": "state"}); err == nil || len(ep.sent) != 0 {
		t.Fatalf("err %v, sent %d: a command went out with no record", err, len(ep.sent))
	}
}

func TestAnEndpointErrorIsRecordedAndReturned(t *testing.T) {
	var events []Event
	ep := &fakeEndpoint{err: errors.New("connection reset"), events: &events, t: t}
	r := RecordedEndpoint{Inner: ep, Log: func(e Event) error { events = append(events, e); return nil }, Step: "pass 1"}
	if _, err := r.Send(map[string]any{"op": "state"}); err == nil || err.Error() != "connection reset" {
		t.Fatalf("err = %v", err)
	}
	if end := events[len(events)-1]; end.Err != "connection reset" || end.Step != "pass 1" {
		t.Errorf("end event %+v", end)
	}
}

func TestAReplyThatCannotBeWrittenAsJSONIsAnErrorToo(t *testing.T) {
	var events []Event
	ep := &fakeEndpoint{reply: map[string]any{"ok": make(chan int)}, events: &events, t: t}
	r := RecordedEndpoint{Inner: ep, Log: func(e Event) error { events = append(events, e); return nil }}
	if _, err := r.Send(map[string]any{"op": "state"}); err == nil || !strings.Contains(err.Error(), "JSON") {
		t.Fatalf("err = %v", err)
	}
	if end := events[len(events)-1]; end.Err == "" {
		t.Errorf("the end event has no error: %+v", end)
	}
}

func TestAReplyWhoseRecordFailsIsReturnedWithAnError(t *testing.T) {
	var events []Event
	ep := &fakeEndpoint{reply: map[string]any{"ok": true}, events: &events, t: t}
	n := 0
	r := RecordedEndpoint{Inner: ep, Log: func(e Event) error {
		events = append(events, e)
		n++
		if n == twoEvents {
			return errors.New("disk full")
		}
		return nil
	}}
	reply, err := r.Send(map[string]any{"op": "state"})
	if err == nil || reply["ok"] != true || !strings.Contains(err.Error(), "disk full") {
		t.Fatalf("reply %v err %v", reply, err)
	}
}

func TestACommandThatCouldNotStartIsAWarnRecordWithTheError(t *testing.T) {
	f := newFixture(t)
	rec, err := OpenRecord(f.work)
	if err != nil {
		t.Fatal(err)
	}
	f.cfg.Log = EventLogger(rec)
	f.runner.events = nil
	f.runner.errOn = "pgrep"
	res := f.execute()
	if err := rec.Close(); err != nil {
		t.Fatal(err)
	}
	if res.FailedStep != "scope and display" {
		t.Fatalf("%+v", res)
	}
	found := false
	for _, r := range readRecords(t, RecordPath(f.work)) {
		if r["event"] == "command" && r["phase"] == PhaseEnd && r["level"] == "warn" && r["error"] == "could not start pgrep" {
			found = true
			if _, has := r["detail"]; has {
				t.Errorf("a command that did not start has an exit detail: %v", r)
			}
		}
	}
	if !found {
		t.Error("no warn record names the command's error")
	}
}

func TestACommandWhoseStartRecordFailsIsNotRunInAStepThatStartsThings(t *testing.T) {
	f := newFixture(t)
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Phase == PhaseStart && strings.Contains(e.Command, "systemd-run") {
			return errors.New("disk full")
		}
		return nil
	}
	f.runner.events = nil
	res := f.execute()
	if res.FailedStep != "scope and display" || !strings.Contains(res.Steps[scopeStep].Error, "not started") {
		t.Fatalf("%+v", res)
	}
	for _, c := range f.runner.cmds {
		if c.Name == "systemd-run" {
			t.Errorf("the game was started although its start record failed: %s", c.String())
		}
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v1" {
		t.Errorf("the saved sign-in is %q", b)
	}
}

func TestADisplayServerWhoseStartRecordFailsIsNotStarted(t *testing.T) {
	f := newFixture(t)
	f.runner.pgrepExit = 1
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Phase == PhaseStart && strings.HasPrefix(e.Command, "Xvfb") {
			return errors.New("disk full")
		}
		return nil
	}
	f.runner.events = nil
	res := f.execute()
	if res.FailedStep != "scope and display" || len(f.runner.started) != 0 {
		t.Fatalf("%+v started %v", res, f.runner.started)
	}
}

func TestARecordFailureInALaterStepDoesNotReplaceTheStepThatFailed(t *testing.T) {
	f := newFixture(t)
	f.runner.scope = func(Cmd) (int, string) { return launcherFailed, "no\n" }
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Step == "record" {
			return errors.New("disk full")
		}
		return nil
	}
	f.runner.events = nil
	res := f.execute()
	if res.FailedStep != "scope and display" || res.RecordError != "disk full" {
		t.Fatalf("FailedStep %q RecordError %q", res.FailedStep, res.RecordError)
	}
}
