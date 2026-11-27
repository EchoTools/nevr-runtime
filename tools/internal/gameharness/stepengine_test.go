package gameharness

import (
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

// Named values of the engine tests.
const (
	portLine       = "[NEVR.SCENARIO] control listening on 127.0.0.1:38015\n"
	testPort       = 38015
	smallTimeout   = 5
	longLine       = 400
	sleepsToAppear = 3
	friendID       = 10
	partyID        = 5
	roomID         = 7
	invitableOne   = 1
	secondsPerStep = 2
	twoCommands    = 2
	// statetimeoutPolls is how many times a 3 s state_until asks: once at 0 s, 1 s and 2 s.
	statetimeoutPolls = 3
	ms1234            = 1234 * time.Millisecond
	ms1250            = 1250 * time.Millisecond
	ms1350            = 1350 * time.Millisecond
	ms40              = 40 * time.Millisecond
	invitableTwo      = 2
	shortTimeout      = 2 * time.Second
	tinyTimeout       = 50 * time.Millisecond
	readBuffer        = 4096
	oneSecondTick     = 1
)

// fakeConsole is a console whose text a test (or a Sleep hook) appends to.
type fakeConsole struct{ text string }

func (f *fakeConsole) Text() string { return f.text }

// fakeEnv is an engine environment on a fake clock: Sleep advances the clock and runs onSleep, which can append to the console, so
// a wait sees the game "write" while it waits.
type fakeEnv struct {
	console *fakeConsole
	now     time.Time
	sleeps  int
	onSleep func(n int)
	alive   bool
	halted  string
	replies []map[string]any
	sent    []map[string]any
	dials   int
	dialErr error
	logged  []Event
	logErr  error
}

func newFakeEnv(console string) *fakeEnv {
	return &fakeEnv{console: &fakeConsole{text: console}, now: time.Unix(0, 0), alive: true}
}

type scriptedEndpoint struct{ env *fakeEnv }

func (f scriptedEndpoint) Send(command map[string]any) (map[string]any, error) {
	f.env.sent = append(f.env.sent, command)
	if len(f.env.replies) == 0 {
		return nil, errors.New("no reply queued")
	}
	reply := f.env.replies[0]
	if len(f.env.replies) > 1 {
		f.env.replies = f.env.replies[1:]
	}
	return reply, nil
}

func (f *fakeEnv) env() StepEnv {
	e := StepEnv{
		Console: f.console,
		Clock: Clock{
			Now: func() time.Time { return f.now },
			Sleep: func(d time.Duration) {
				f.sleeps++
				f.now = f.now.Add(d)
				if f.onSleep != nil {
					f.onSleep(f.sleeps)
				}
			},
		},
		Alive:  func() bool { return f.alive },
		Halted: func() string { return f.halted },
		Dial: func(port int) (Endpoint, error) {
			f.dials++
			if f.dialErr != nil {
				return nil, f.dialErr
			}
			if port != testPort {
				return nil, fmt.Errorf("unexpected port %d", port)
			}
			return scriptedEndpoint{f}, nil
		},
	}
	return e
}

func (f *fakeEnv) withLog() StepEnv {
	e := f.env()
	e.Log = func(ev Event) error {
		f.logged = append(f.logged, ev)
		return f.logErr
	}
	return e
}

func okReply(fields map[string]any) map[string]any {
	r := map[string]any{"ok": true}
	for k, v := range fields {
		r[k] = v
	}
	return r
}

func stepOf(t *testing.T, kind string, body string) Step {
	t.Helper()
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    " + kind + ": " + body + "\n")
	if err != nil {
		t.Fatal(err)
	}
	return sc.Steps[0]
}

func runOne(t *testing.T, f *fakeEnv, s Step) (StepOutcome, bool) {
	t.Helper()
	out, ok := RunSteps(Scenario{Name: "t", Steps: []Step{s}}, f.env())
	return out[0], ok
}

func TestWaitLogReturnsTheMatchCutToTheDetailLimit(t *testing.T) {
	f := newFakeEnv("boot\nready " + strings.Repeat("x", longLine) + "\n")
	o, ok := runOne(t, f, stepOf(t, "wait_log", "{pattern: 'ready x+', timeout: 5}"))
	if !ok || o.Result != StepPass || len([]rune(o.Detail)) != detailLimit || !strings.HasPrefix(o.Detail, "ready xxx") {
		t.Fatalf("%+v ok=%v", o, ok)
	}
}

func TestWaitLogWithoutATimeoutWaitsForTheLineAsLongAsTheGameRuns(t *testing.T) {
	f := newFakeEnv("loading\n")
	f.onSleep = func(n int) {
		if n == sleepsToAppear {
			f.console.text += "in game\n"
		}
	}
	o, _ := runOne(t, f, stepOf(t, "wait_log", "{pattern: in game}"))
	if o.Result != StepPass || f.sleeps != sleepsToAppear {
		t.Fatalf("%+v sleeps=%d", o, f.sleeps)
	}
}

func TestWaitLogTimeoutNamesTheLastStateAndTheLastWarnings(t *testing.T) {
	f := newFakeEnv("NetGame switching state (from a, to b)\nwarn one\nerror two\nwarn three\nwarn four\n")
	o, ok := runOne(t, f, stepOf(t, "wait_log", "{pattern: never, timeout: 2}"))
	want := "no line matching /never/ within 2 s; last state: NetGame switching state (from a, to b); " +
		"last warnings/errors: ['error two', 'warn three', 'warn four']"
	if ok || o.Result != StepFail || o.Detail != want {
		t.Fatalf("%+v\nwant %s", o, want)
	}
	if f.sleeps != int(shortTimeout/fatalPollInterval) {
		t.Fatalf("polled %d times", f.sleeps)
	}
}

func TestAFatalLineStopsAWaitAndIsQuoted(t *testing.T) {
	for _, line := range []string{
		"DirectX error: E_OUTOFMEMORY",
		"[NEVR.CRASH] HandleCrashDump ENTERED",
		"[NEVR.FATAL] boom",
		"NetGame switching state (from logging in, to login failed)",
		"NetGame switching state (from x, to service unavailable)",
		"NetGame switching state (from x, to logged out)",
		"Lost connection to the login service",
		"NetClientLobby switching state (from x, to timed out)",
		"Disconnected from server due to timeout",
		"Unknown error while loading the game",
		"no driver could be loaded",
	} {
		f := newFakeEnv("ok\n12:00 " + line + " tail\nmore\n")
		o, ok := runOne(t, f, stepOf(t, "wait_log", "{pattern: never}"))
		want := "the game logged a fatal line before /never/: 12:00 " + line + " tail"
		if ok || o.Detail != want || f.sleeps != 0 {
			t.Errorf("%s: %+v", line, o)
		}
	}
}

func TestAFatalLineAfterTheStartDoesNotStopTheWaitBeforeIt(t *testing.T) {
	f := newFakeEnv("Disconnected from server due to timeout\nwanted\n")
	o, _ := runOne(t, f, stepOf(t, "wait_log", "{pattern: wanted, timeout: 1}"))
	if o.Result != StepPass {
		t.Fatalf("a match wins over a fatal line elsewhere: %+v", o)
	}
}

func TestAWaitStopsWhenTheGameIsGoneOrTheHostStoppedIt(t *testing.T) {
	f := newFakeEnv("hello\nwarn w\n")
	f.alive = false
	o, _ := runOne(t, f, stepOf(t, "wait_log", "{pattern: never}"))
	if !strings.HasPrefix(o.Detail, "the game exited before /never/; last state: none logged; last warnings/errors: ['warn w']") {
		t.Fatalf("%+v", o)
	}
	f = newFakeEnv("hello\n")
	f.halted = "the host stopped the game (runtime_refused)"
	o, _ = runOne(t, f, stepOf(t, "wait_log", "{pattern: never}"))
	if o.Detail != "the host stopped the game (runtime_refused); before /never/" {
		t.Fatalf("%+v", o)
	}
}

func TestExpectLogLooksOnlyAfterTheLastAction(t *testing.T) {
	f := newFakeEnv(portLine + "old line\n")
	f.replies = []map[string]any{okReply(nil)}
	f.onSleep = func(int) {}
	sc := Scenario{Name: "t", Steps: []Step{
		stepOf(t, "fire", "{action: go}"),
		stepOf(t, "expect_log", "{pattern: old line, timeout: 1}"),
	}}
	out, ok := RunSteps(sc, f.env())
	if ok || out[0].Result != StepPass || out[1].Result != StepFail ||
		!strings.HasPrefix(out[1].Detail, "no line matching /old line/ within 1 s after the last action; ") {
		t.Fatalf("%+v", out)
	}
	f = newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	f.onSleep = func(int) {}
	appear := func(Step) {}
	_ = appear
	sc = Scenario{Name: "t", Steps: []Step{
		stepOf(t, "fire", "{action: go}"),
		stepOf(t, "expect_log", "{pattern: 'done \\d+'}"),
	}}
	f.onSleep = func(n int) { f.console.text += "done 42\n" }
	out, ok = RunSteps(sc, f.env())
	if !ok || out[1].Detail != "done 42" {
		t.Fatalf("%+v", out)
	}
}

func TestExpectLogFailureShowsTheDiagnoseLines(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	f.onSleep = func(int) {
		f.console.text += "refused: code 5\nrefused: code 6\nrefused: code 7\nrefused: code 8\nrefused: code 9\n"
	}
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    fire: {action: go}\n  - name: b\n    expect_log: {pattern: nope, timeout: 1}\n    diagnose: ['refused: code \\d']\n")
	if err != nil {
		t.Fatal(err)
	}
	out, _ := RunSteps(sc, f.env())
	if !strings.Contains(out[1].Detail, "; instead: refused: code 5 | refused: code 6 | refused: code 7 | refused: code 8; last state") {
		t.Fatalf("%s", out[1].Detail)
	}
}

func TestExpectLogDefaultTimeoutIsTenSeconds(t *testing.T) {
	f := newFakeEnv("")
	o, _ := runOne(t, f, stepOf(t, "expect_log", "{pattern: nope}"))
	if !strings.Contains(o.Detail, "within 10 s after the last action") || f.sleeps != int(defaultExpectTimeout/fatalPollInterval) {
		t.Fatalf("%+v sleeps=%d", o, f.sleeps)
	}
}

func TestFireAndInjectSendTheOpAndTheFields(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(map[string]any{"queued": json.Number("3")})}
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    inject: {msg: PartyJoinFailure, party: 0, code: 5}\n  - name: b\n    fire: {action: x}\n")
	if err != nil {
		t.Fatal(err)
	}
	out, ok := RunSteps(sc, f.env())
	if !ok || len(f.sent) != twoCommands || f.dials != 1 {
		t.Fatalf("%+v sent=%v dials=%d", out, f.sent, f.dials)
	}
	if f.sent[0]["op"] != "inject" || f.sent[0]["msg"] != "PartyJoinFailure" || f.sent[1]["op"] != "fire" || f.sent[1]["action"] != "x" {
		t.Fatalf("%v", f.sent)
	}
	if out[0].Detail != `{"ok":true,"queued":3}` {
		t.Fatalf("%q", out[0].Detail)
	}
}

func TestACommandThatTheGameRefusesFailsTheStep(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{{"ok": false, "error": "no such action"}}
	o, ok := runOne(t, f, stepOf(t, "fire", "{action: x}"))
	if ok || o.Detail != "fire failed: no such action" {
		t.Fatalf("%+v", o)
	}
}

func TestSaveCarriesAReplyFieldToLaterSteps(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(map[string]any{"party_id": json.Number("77")}), okReply(nil)}
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    fire: {action: make}\n    save: {pid: party_id}\n  - name: b\n    inject: {msg: m, party: '${pid}', note: 'p${pid}x'}\n")
	if err != nil {
		t.Fatal(err)
	}
	out, ok := RunSteps(sc, f.env())
	if !ok {
		t.Fatalf("%+v", out)
	}
	if f.sent[1]["party"] != json.Number("77") || f.sent[1]["note"] != "p77x" {
		t.Fatalf("the saved value keeps its type for a whole variable: %#v", f.sent[1])
	}
}

func TestSaveOfAMissingReplyFieldFailsTheStep(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(map[string]any{"a": json.Number("1")})}
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    fire: {action: make}\n    save: {pid: party_id}\n")
	if err != nil {
		t.Fatal(err)
	}
	out, ok := RunSteps(sc, f.env())
	if ok || out[0].Detail != `fire reply has no 'party_id' to save as pid: {"a":1,"ok":true}` {
		t.Fatalf("%+v", out)
	}
}

func TestStateUntilPollsUntilTheStateMatchesAndSavesAPath(t *testing.T) {
	f := newFakeEnv(portLine)
	notYet := okReply(map[string]any{"party": map[string]any{"joinable": false, "id": json.Number("3")}})
	there := okReply(map[string]any{"party": map[string]any{"joinable": true, "id": json.Number("9")}})
	f.replies = []map[string]any{notYet, notYet, there}
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    state_until: {party_joinable: true, timeout: 10, save: {pid: party.id}}\n  - name: b\n    inject: {msg: m, party: '${pid}'}\n")
	if err != nil {
		t.Fatal(err)
	}
	out, ok := RunSteps(sc, f.env())
	if !ok || out[0].Detail != "party id=9 joinable=True members=None" || f.sleeps != twoCommands {
		t.Fatalf("%+v sleeps=%d", out, f.sleeps)
	}
	if f.sent[0]["op"] != "state" || f.sent[len(f.sent)-1]["party"] != json.Number("9") {
		t.Fatalf("%v", f.sent)
	}
}

func TestStateUntilTimesOutWithTheLastDetail(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(map[string]any{"party": map[string]any{"joinable": false}})}
	o, ok := runOne(t, f, stepOf(t, "state_until", "{party_joinable: true, timeout: 3}"))
	if ok || !strings.HasPrefix(o.Detail, "condition not met: party id=None joinable=False members=None; last state: none logged") {
		t.Fatalf("%+v", o)
	}
	if len(f.sent) != int(statetimeoutPolls) {
		t.Fatalf("asked %d times", len(f.sent))
	}
}

func TestStateUntilStopsOnAFatalLineAndOnAStateErrorAndAnUnknownCheck(t *testing.T) {
	f := newFakeEnv(portLine + "[NEVR.FATAL] x\n")
	f.replies = []map[string]any{okReply(nil)}
	o, _ := runOne(t, f, stepOf(t, "state_until", "{party_joinable: true}"))
	if !strings.HasPrefix(o.Detail, "the game logged a fatal line before the state held: [NEVR.FATAL] x") {
		t.Fatalf("%+v", o)
	}
	f = newFakeEnv(portLine)
	f.replies = []map[string]any{{"ok": false, "error": "not ready"}}
	o, _ = runOne(t, f, stepOf(t, "state_until", "{party_joinable: true}"))
	if o.Detail != "state failed: not ready" {
		t.Fatalf("%+v", o)
	}
	f = newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	o, _ = runOne(t, f, stepOf(t, "state_until", "{bogus: 1, timeout: 3}"))
	if o.Detail != "state_until has no known check: [bogus timeout]" {
		t.Fatalf("%+v", o)
	}
}

func TestTheEndpointNeedsItsPortAndConnectsOnce(t *testing.T) {
	f := newFakeEnv("no port here\n")
	o, _ := runOne(t, f, stepOf(t, "fire", "{action: x}"))
	if o.Detail != "the control endpoint never logged its port (is this the mingw-scenario DLL?)" {
		t.Fatalf("%+v", o)
	}
	f = newFakeEnv(portLine)
	f.dialErr = errors.New("connection refused")
	o, _ = runOne(t, f, stepOf(t, "fire", "{action: x}"))
	if o.Detail != "cannot connect to the control endpoint on port 38015: connection refused" {
		t.Fatalf("%+v", o)
	}
}

func TestAFailedStepSkipsTheRest(t *testing.T) {
	f := newFakeEnv("")
	sc := Scenario{Name: "t", Steps: []Step{
		stepOf(t, "expect_log", "{pattern: nope, timeout: 1}"),
		stepOf(t, "fire", "{action: x}"),
	}}
	out, ok := RunSteps(sc, f.env())
	if ok || out[0].Result != StepFail || out[1].Result != StepSkip || len(f.sent) != 0 {
		t.Fatalf("%+v", out)
	}
}

func TestEachStepReportsItsSecondsToOneDecimal(t *testing.T) {
	f := newFakeEnv("")
	f.onSleep = func(n int) {
		if n == secondsPerStep*int(time.Second/fatalPollInterval)-1 {
			f.console.text = "x"
		}
	}
	o, _ := runOne(t, f, stepOf(t, "wait_log", "{pattern: x}"))
	if o.Seconds != float64(secondsPerStep)-fatalPollInterval.Seconds() {
		t.Fatalf("%+v", o)
	}
}

func TestAStepsCommandWhoseRecordCannotBeWrittenIsNotSent(t *testing.T) {
	f := newFakeEnv(portLine)
	f.logErr = errors.New("disk full")
	sc := Scenario{Name: "t", Steps: []Step{stepOf(t, "fire", "{action: x}")}}
	out, ok := RunSteps(sc, f.withLog())
	if ok || len(f.sent) != 0 || !strings.Contains(out[0].Detail, "not sent, the record cannot be written: disk full") {
		t.Fatalf("%+v sent=%v", out, f.sent)
	}
}

func TestEveryCommandAndReplyIsRecorded(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	sc := Scenario{Name: "t", Steps: []Step{stepOf(t, "fire", "{action: x}")}}
	if _, ok := RunSteps(sc, f.withLog()); !ok {
		t.Fatal("not ok")
	}
	if len(f.logged) != twoCommands || f.logged[0].Phase != PhaseStart || f.logged[1].Phase != PhaseEnd ||
		!strings.Contains(f.logged[0].Command, `"op":"fire"`) {
		t.Fatalf("%+v", f.logged)
	}
}

func TestAStepOfAnUnknownKindOrABadPatternFails(t *testing.T) {
	f := newFakeEnv("")
	out, ok := RunSteps(Scenario{Steps: []Step{{Name: "s", Kind: "dance", Spec: map[string]any{}}}}, f.env())
	if ok || !strings.HasPrefix(out[0].Detail, `the step kind "dance" is not one of wait_log`) {
		t.Fatalf("%+v", out)
	}
	o, _ := runOne(t, f, stepOf(t, "wait_log", "{pattern: '(?=x)', timeout: 1}"))
	if !strings.HasPrefix(o.Detail, "the pattern /(?=x)/ is not a valid regular expression") {
		t.Fatalf("%+v", o)
	}
	o, _ = runOne(t, f, stepOf(t, "wait_log", "{timeout: 1}"))
	if o.Detail != "the step has no pattern" {
		t.Fatalf("%+v", o)
	}
	o, _ = runOne(t, f, stepOf(t, "wait_log", "{pattern: 5, timeout: 1}"))
	if o.Detail != "pattern must be text, not 5" {
		t.Fatalf("%+v", o)
	}
	o, _ = runOne(t, f, stepOf(t, "wait_log", "{pattern: x, timeout: soon}"))
	if o.Detail != "timeout: 'soon' is not a number" {
		t.Fatalf("%+v", o)
	}
}

// TestEveryPatternOfTheScenarioFilesIsARegularExpressionGoReads: the scenario files were written for Python's re; each pattern the
// 26 files hold must also compile as an RE2 expression, or the step would fail on its pattern and not on the game.
func TestEveryPatternOfTheScenarioFilesIsARegularExpressionGoReads(t *testing.T) {
	files, err := filepath.Glob(filepath.Join(scenarioDir, "*.yaml"))
	if err != nil || len(files) == 0 {
		t.Fatalf("no scenario files: %v", err)
	}
	patterns, backrefs := 0, 0
	for _, file := range files {
		src, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		sc, err := ParseScenario(string(src))
		if err != nil {
			t.Fatalf("%s: %v", file, err)
		}
		for _, s := range sc.Steps {
			var texts []string
			if p, ok := s.Spec["pattern"].(string); ok {
				texts = append(texts, p)
			}
			texts = append(texts, s.Diagnose...)
			for _, p := range texts {
				patterns++
				if _, err := regexp.Compile(substituteForCompile(p)); err != nil {
					if p == backrefPattern {
						backrefs++
						continue
					}
					t.Errorf("%s step %q: /%s/: %v", filepath.Base(file), s.Name, p, err)
				}
			}
		}
	}
	if patterns == 0 {
		t.Fatal("no patterns read")
	}
	if backrefs != 1 {
		t.Fatalf("the one known backreference pattern was read %d times; when #2921 is fixed this exception goes", backrefs)
	}
}

// backrefPattern is ui_text.yaml's pattern with a backreference, which RE2 cannot read. KNOWN-WRONG #2921: the step cannot run on
// this engine until the issue's work is done; the exception is this one pattern, and the test fails if it is read any other number
// of times than once.
const backrefPattern = `\[NEVR\.UI\] text first write thread=(\d+) game_loop_thread=\1`

// substituteForCompile puts a plain word where a ${name} stands, which a run fills from a save.
func substituteForCompile(p string) string {
	return regexp.MustCompile(`\$\{[A-Za-z0-9_]+\}`).ReplaceAllString(p, "x")
}

func TestFileConsoleReadsAfreshRemovesColoursAndIsEmptyBeforeTheFileExists(t *testing.T) {
	path := filepath.Join(t.TempDir(), "console.log")
	c := FileConsole{Path: path}
	if c.Text() != "" {
		t.Fatal("a missing file is empty text")
	}
	if err := os.WriteFile(path, []byte("\x1b[31mred\x1b[0m line\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	if got := c.Text(); got != "red line\n" {
		t.Fatalf("%q", got)
	}
	if err := os.WriteFile(path, []byte("red line\nmore\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	if got := c.Text(); got != "red line\nmore\n" {
		t.Fatalf("%q", got)
	}
}

// serveOnce listens on a free loopback port, calls handle with the first connection and returns the port.
func serveOnce(t *testing.T, handle func(net.Conn)) int {
	t.Helper()
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { l.Close() })
	go func() {
		c, err := l.Accept()
		if err != nil {
			return
		}
		defer c.Close()
		handle(c)
	}()
	return l.Addr().(*net.TCPAddr).Port
}

func TestTCPEndpointSendsOneLineAndReadsOneLineKeepingIntegers(t *testing.T) {
	var got string
	port := serveOnce(t, func(c net.Conn) {
		buf := make([]byte, readBuffer)
		n, _ := c.Read(buf)
		got = string(buf[:n])
		_, _ = c.Write([]byte(`{"ok":true,"id":12345678901234567,"half":1.5}` + "\n"))
	})
	ep, err := DialEndpoint(port)
	if err != nil {
		t.Fatal(err)
	}
	defer ep.(*TCPEndpoint).Close()
	reply, err := ep.Send(map[string]any{"op": "state"})
	if err != nil {
		t.Fatal(err)
	}
	if got != `{"op":"state"}`+"\n" || reply["id"] != json.Number("12345678901234567") || reply["half"] != json.Number("1.5") {
		t.Fatalf("sent %q reply %#v", got, reply)
	}
}

func TestTCPEndpointReportsAClosedConnectionAndABadReply(t *testing.T) {
	port := serveOnce(t, func(c net.Conn) {
		buf := make([]byte, readBuffer)
		_, _ = c.Read(buf)
	})
	ep, err := DialEndpoint(port)
	if err != nil {
		t.Fatal(err)
	}
	defer ep.(*TCPEndpoint).Close()
	if _, err := ep.Send(map[string]any{"op": "state"}); err == nil || err.Error() != "control endpoint closed the connection" {
		t.Fatalf("%v", err)
	}
	port = serveOnce(t, func(c net.Conn) {
		buf := make([]byte, readBuffer)
		_, _ = c.Read(buf)
		_, _ = c.Write([]byte("[1]\n"))
	})
	ep, err = DialEndpoint(port)
	if err != nil {
		t.Fatal(err)
	}
	defer ep.(*TCPEndpoint).Close()
	if _, err := ep.Send(map[string]any{"op": "state"}); err == nil || !strings.Contains(err.Error(), "not a JSON object") {
		t.Fatalf("%v", err)
	}
}

func TestTCPEndpointGivesUpAfterItsTimeout(t *testing.T) {
	release := make(chan struct{})
	t.Cleanup(func() { close(release) })
	port := serveOnce(t, func(c net.Conn) {
		buf := make([]byte, readBuffer)
		_, _ = c.Read(buf)
		<-release
	})
	ep, err := dialEndpoint(port, tinyTimeout)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := ep.Send(map[string]any{"op": "state"}); err == nil || !strings.Contains(err.Error(), "timeout") {
		t.Fatalf("%v", err)
	}
}

func TestAFatalLineBeforeTheLastActionDoesNotStopAnExpectAfterIt(t *testing.T) {
	f := newFakeEnv(portLine + "Disconnected from server due to timeout\n")
	f.replies = []map[string]any{okReply(nil)}
	f.onSleep = func(int) { f.console.text += "wanted\n" }
	sc := Scenario{Name: "t", Steps: []Step{
		stepOf(t, "fire", "{action: x}"),
		stepOf(t, "expect_log", "{pattern: wanted, timeout: 3}"),
	}}
	out, ok := RunSteps(sc, f.env())
	if !ok || out[1].Detail != "wanted" {
		t.Fatalf("%+v", out)
	}
}

func TestAnExpectStopsOnAFatalLineAfterTheLastAction(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	f.onSleep = func(int) { f.console.text += "[NEVR.FATAL] late\n" }
	sc := Scenario{Name: "t", Steps: []Step{
		stepOf(t, "fire", "{action: x}"),
		stepOf(t, "expect_log", "{pattern: wanted, timeout: 3}"),
	}}
	out, _ := RunSteps(sc, f.env())
	if out[1].Detail != "the game logged a fatal line before /wanted/: [NEVR.FATAL] late" {
		t.Fatalf("%+v", out)
	}
}

func TestStateUntilWithoutATimeoutGivesUpAfterFifteenSeconds(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{okReply(nil)}
	o, _ := runOne(t, f, stepOf(t, "state_until", "{party_joinable: true}"))
	if !strings.HasPrefix(o.Detail, "condition not met") || f.sleeps != int(defaultStateTimeout/statePollInterval) {
		t.Fatalf("%+v sleeps=%d", o, f.sleeps)
	}
}

func TestSecondsAreRoundedToOneDecimal(t *testing.T) {
	for d, want := range map[time.Duration]float64{
		ms1234: 1.2, ms1250: 1.2, ms1350: 1.4, ms40: 0, 0: 0,
	} {
		if got := roundSeconds(d); got != want {
			t.Errorf("roundSeconds(%v) = %v, want %v", d, got, want)
		}
	}
}

func TestFriendInvitableMeansTheFieldIsExactlyOne(t *testing.T) {
	state := func(v int64) map[string]any {
		return map[string]any{"friends": []any{map[string]any{"id": int64(friendID), "online": int64(1), "invitable": v}}}
	}
	for v, want := range map[int64]bool{0: false, invitableOne: true, invitableTwo: false} {
		ok, _, err := stateMatches(state(v), map[string]any{"friend_invitable": int64(friendID)})
		if err != nil || ok != want {
			t.Errorf("invitable=%d: ok=%v err=%v", v, ok, err)
		}
	}
}

func TestASavePathEntersMapsAndNotLists(t *testing.T) {
	state := map[string]any{"a": map[string]any{"b": int64(partyID)}, "l": []any{int64(1)}}
	if got := StateValue(state, "a.b"); got != int64(partyID) {
		t.Errorf("a.b = %#v", got)
	}
	if got := StateValue(state, "l.0"); got != nil {
		t.Errorf("l.0 = %#v: a save does not index a list, as the Python runner's state_value does not", got)
	}
}
