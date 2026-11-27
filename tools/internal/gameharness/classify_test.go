package gameharness

import (
	"strings"
	"testing"
)

// consoleOf is a console whose NetGame line and last line carry the game's timestamps.
func consoleOf(stateAt, lastAt string) string {
	return "2026-11-27T12:30:00.000Z [NETGAME] NetGame switching state (from logging in, to logged in)\n" +
		stateAt + " [NETGAME] NetGame switching state (from lobby, to loading level)\n" +
		lastAt + " [NEVR.PERF] frame\n"
}

func timedOut(t *testing.T, console string) StepOutcome {
	t.Helper()
	f := newFakeEnv(console)
	o, ok := runOne(t, f, stepOf(t, KindWaitLog, "{pattern: 'to in game', timeout: 0}"))
	if ok || o.Result != StepFail {
		t.Fatalf("the step did not fail: %+v", o)
	}
	return o
}

func TestAStateChangeInTheLastMinuteIsABudgetExhaustedWhileStillLoading(t *testing.T) {
	o := timedOut(t, consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	if o.Classification != "budget exhausted while still loading (state loading level)" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAStateChangeLongBeforeTheLastLineIsAStall(t *testing.T) {
	o := timedOut(t, consoleOf("2026-11-27T12:37:06.544Z", "2026-11-27T12:42:06.544Z"))
	if o.Classification != "stalled since 2026-11-27T12:37:06.544Z in state loading level" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAStateChangeExactlyAMinuteBeforeTheLastLineIsStillLoading(t *testing.T) {
	o := timedOut(t, consoleOf("2026-11-27T12:41:06.544Z", "2026-11-27T12:42:06.544Z"))
	if !strings.HasPrefix(o.Classification, "budget exhausted while still loading") {
		t.Fatalf("%q", o.Classification)
	}
}

func TestATimestampThatDoesNotParseIsNoTimestamp(t *testing.T) {
	o := timedOut(t, consoleOf("2026-13-45T99:99:99.000Z", "2026-11-27T12:42:06.544Z"))
	if !strings.Contains(o.Classification, "carries no timestamps") {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAConsoleWithNoStateChangeSaysSo(t *testing.T) {
	if o := timedOut(t, "2026-11-27T12:42:06.544Z [NEVR.PERF] frame\n"); o.Classification != "no state change logged" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAConsoleWithoutTimestampsCannotTellAStallFromASlowLoad(t *testing.T) {
	o := timedOut(t, "NetGame switching state (from lobby, to loading level)\nframe\n")
	if !strings.Contains(o.Classification, "carries no timestamps") || !strings.Contains(o.Classification, "loading level") {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAFailureThatIsNotATimeoutHasNoClassification(t *testing.T) {
	f := newFakeEnv(consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	f.alive = false
	o, _ := runOne(t, f, stepOf(t, KindWaitLog, "{pattern: 'to in game'}"))
	if o.Result != StepFail || o.Classification != "" {
		t.Fatalf("%+v", o)
	}
}

func TestATimedOutStepAfterAnotherStepIsClassifiedOnItsOwn(t *testing.T) {
	f := newFakeEnv(consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	sc, err := ParseScenario("name: t\nsteps:\n  - name: lobby\n    wait_log: {pattern: 'to loading level', timeout: 0}\n" +
		"  - name: in game\n    expect_log: {pattern: 'to in game', timeout: 0}\n  - name: state\n    state_until: {party_joinable: true, timeout: 0}\n")
	if err != nil {
		t.Fatal(err)
	}
	out, _ := RunSteps(sc, f.env())
	if out[0].Classification != "" || out[1].Classification == "" {
		t.Fatalf("%+v", out)
	}
}

func TestAStateUntilThatRunsOutOfTimeIsClassified(t *testing.T) {
	f := newFakeEnv(portLine + consoleOf("2026-11-27T12:37:06.544Z", "2026-11-27T12:42:06.544Z"))
	f.replies = []map[string]any{okReply(map[string]any{"party": map[string]any{"joinable": false}})}
	o, _ := runOne(t, f, stepOf(t, KindStateUntil, "{party_joinable: true, timeout: 1}"))
	if !strings.HasPrefix(o.Classification, "stalled since") {
		t.Fatalf("%+v", o)
	}
}

func TestTheScenarioStepsErrorSaysWhichKindOfTimeoutItWas(t *testing.T) {
	f := newFixture(t)
	gameWrites(f, "other\n", consoleOf("2026-11-27T12:37:06.544Z", "2026-11-27T12:42:06.544Z"))
	f.cfg.Scenario = scenarioOf(t, "name: t\nsteps:\n  - name: in game\n    wait_log: {pattern: 'to in game', timeout: 0}\n")
	res := f.execute()
	if e := res.Steps[scenarioStep].Error; res.FailedStep != scenarioStepName || !strings.Contains(e, "stalled since 2026-11-27T12:37:06.544Z in state loading level") {
		t.Fatalf("%q: %q", res.FailedStep, e)
	}
}

// runTwoRefusal is the bridge's line from run 2's console.
const runTwoRefusal = "2026-11-27T13:09:40.694Z info [NEVR.WS] lobby session failure conn=2 code=6 reason=lobby_no_crossplay group=C67FA242-31D8-4CB1-937A-AD6763343E21 message_bytes=64 party_id=none party_size=0 party_leader=no last_request=find last_request_age_ms=402 request_outstanding=yes"

func TestARefusalAfterTheLastStateChangeIsNamedBeforeAnyStallOrLoad(t *testing.T) {
	console := "2026-11-27T13:01:00.000Z info [EVR] [NETGAME] NetGame switching state (from loading global, to lobby)\n" +
		runTwoRefusal + "\n2026-11-27T13:09:41.000Z info [NEVR.PERF] frame\n"
	if o := timedOut(t, console); o.Classification != "refused by the service: code=6 reason=lobby_no_crossplay" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalBeforeTheLastStateChangeIsNotNamed(t *testing.T) {
	console := runTwoRefusal + "\n" + consoleOf("2026-11-27T13:10:00.000Z", "2026-11-27T13:10:10.000Z")
	if o := timedOut(t, console); o.Classification != "budget exhausted while still loading (state loading level)" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalWithoutAParseableTimestampIsNotNamed(t *testing.T) {
	console := consoleOf("2026-11-27T13:01:00.000Z", "2026-11-27T13:09:41.000Z") +
		"2026-13-45T99:99:99.000Z info [NEVR.WS] lobby session failure conn=2 code=6 reason=lobby_no_crossplay\n" +
		"[NEVR.WS] lobby session failure conn=2 code=8 reason=lobby_full\n2026-11-27T13:09:42.000Z info [NEVR.PERF] frame\n"
	if o := timedOut(t, console); !strings.HasPrefix(o.Classification, "stalled since") {
		t.Fatalf("%q", o.Classification)
	}
}
