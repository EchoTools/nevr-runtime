package gameharness

import (
	"strings"
	"testing"
	"time"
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

// timedOutBudget is timedOut for a step whose timeout is the run's wait budget (BudgetTimeout, as applyWaitBudget sets it).
func timedOutBudget(t *testing.T, console string) StepOutcome {
	t.Helper()
	f := newFakeEnv(console)
	s := stepOf(t, KindWaitLog, "{pattern: 'to in game', timeout: 0}")
	s.BudgetTimeout = true
	o, ok := runOne(t, f, s)
	if ok || o.Result != StepFail {
		t.Fatalf("the step did not fail: %+v", o)
	}
	return o
}

func TestAStateChangeInTheLastMinuteUnderTheBudgetIsStillLoading(t *testing.T) {
	o := timedOutBudget(t, consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	if o.Classification != "the wait budget (0 s) ran out while still loading (state loading level)" {
		t.Fatalf("%q", o.Classification)
	}
}

// TestAStepsOwnTimeoutIsNamedAsItsOwnNotAsTheBudget: run 20261127T152436Z-invite-join's party step had its own 60 s timeout, and
// the label said the budget ran out.
func TestAStepsOwnTimeoutIsNamedAsItsOwnNotAsTheBudget(t *testing.T) {
	o := timedOut(t, consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	if o.Classification != "the step's own timeout (0 s) ran out while still loading (state loading level)" {
		t.Fatalf("%q", o.Classification)
	}
}

// TestAGameStateThatIsNotLoadingIsNotSaidToBeLoading: a state whose name does not say loading (the lobby here) is not called
// loading, under the budget or under the step's own timeout. The state is not the step's pattern, so the step still times out.
func TestAGameStateThatIsNotLoadingIsNotSaidToBeLoading(t *testing.T) {
	console := "2026-11-27T12:41:36.000Z [NETGAME] NetGame switching state (from loading global, to lobby)\n" +
		"2026-11-27T12:42:06.544Z [NEVR.PERF] frame\n"
	for _, o := range []StepOutcome{
		timedOutBudget(t, console),
		timedOut(t, console),
	} {
		if strings.Contains(o.Classification, "still loading") || !strings.Contains(o.Classification, "after a state change in the last minute (state lobby)") {
			t.Fatalf("%q", o.Classification)
		}
	}
}

func TestAStateChangeLongBeforeTheLastLineIsAStall(t *testing.T) {
	o := timedOut(t, consoleOf("2026-11-27T12:37:06.544Z", "2026-11-27T12:42:06.544Z"))
	if o.Classification != "stalled since 2026-11-27T12:37:06.544Z in state loading level" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestAStateChangeExactlyAMinuteBeforeTheLastLineIsStillLoading(t *testing.T) {
	o := timedOutBudget(t, consoleOf("2026-11-27T12:41:06.544Z", "2026-11-27T12:42:06.544Z"))
	if !strings.HasPrefix(o.Classification, "the wait budget (0 s) ran out while still loading") {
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

// runTwoConsole is run 2's console around its refusal: the client reached the lobby, the service refused its find, and the
// client fell back to logged in.
const runTwoConsole = "2026-11-27T13:09:39.477Z info [EVR] [NETGAME] NetGame switching state (from loading global, to lobby)\n" +
	runTwoRefusal + "\n" +
	"2026-11-27T13:09:40.783Z warn [EVR] [NSLOBBY] received lobby session failure\n" +
	"2026-11-27T13:09:40.937Z info [EVR] [NETGAME] NetGame switching state (from lobby, to logged in)\n"

// timedOutFrom is timedOut with the wait started at start on the engine's clock.
func timedOutFrom(t *testing.T, console string, start time.Time) StepOutcome {
	t.Helper()
	f := newFakeEnv(console)
	f.now = start
	o, ok := runOne(t, f, stepOf(t, KindWaitLog, "{pattern: 'to in game', timeout: 0}"))
	if ok || o.Result != StepFail {
		t.Fatalf("the step did not fail: %+v", o)
	}
	return o
}

// beforeRunTwo is a wait start before run 2's refusal; afterRunTwo one after it.
var (
	beforeRunTwo = mustTime("2026-11-27T13:00:00Z")
	afterRunTwo  = mustTime("2026-11-27T13:09:41Z")
)

func mustTime(text string) time.Time {
	t, err := time.Parse(time.RFC3339, text)
	if err != nil {
		panic(err)
	}
	return t
}

func TestARefusalInTheWaitWithNoSuccessAfterItIsNamedBeforeAnyStallOrLoad(t *testing.T) {
	if o := timedOutFrom(t, runTwoConsole, beforeRunTwo); o.Classification != "refused by the service: code=6 reason=lobby_no_crossplay" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalThatASuccessFollowsIsNotNamed(t *testing.T) {
	console := runTwoConsole + "2026-11-27T13:09:45.000Z info [NEVR.WS] lobby session success conn=2 lobby=ABC group=DEF\n"
	if o := timedOutFrom(t, console, beforeRunTwo); !strings.HasPrefix(o.Classification, "the step's own timeout (0 s) ran out after a state change in the last minute") {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalStampedBeforeTheWaitStartedIsNotCounted(t *testing.T) {
	if o := timedOutFrom(t, runTwoConsole, afterRunTwo); !strings.HasPrefix(o.Classification, "the step's own timeout (0 s) ran out after a state change in the last minute") {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalWithoutAParseableTimestampIsNotNamed(t *testing.T) {
	console := consoleOf("2026-11-27T13:01:00.000Z", "2026-11-27T13:09:41.000Z") +
		"2026-13-45T99:99:99.000Z info [NEVR.WS] lobby session failure conn=2 code=6 reason=lobby_no_crossplay\n" +
		"[NEVR.WS] lobby session failure conn=2 code=8 reason=lobby_full\n2026-11-27T13:09:42.000Z info [NEVR.PERF] frame\n"
	if o := timedOutFrom(t, console, beforeRunTwo); !strings.HasPrefix(o.Classification, "stalled since") {
		t.Fatalf("%q", o.Classification)
	}
}

// runTwoRefusalAt is the stamp of run 2's refusal line.
var runTwoRefusalAt = mustTime("2026-11-27T13:09:40.694Z")

func TestASuccessBeforeTheRefusalDoesNotCancelIt(t *testing.T) {
	console := "2026-11-27T13:09:30.000Z info [NEVR.WS] lobby session success conn=2 lobby=ABC group=DEF\n" + runTwoConsole
	if o := timedOutFrom(t, console, beforeRunTwo); o.Classification != "refused by the service: code=6 reason=lobby_no_crossplay" {
		t.Fatalf("%q", o.Classification)
	}
}

func TestARefusalStampedExactlyAtTheWaitsStartCountsAndAStartOneNanosecondAfterItDoesNot(t *testing.T) {
	if o := timedOutFrom(t, runTwoConsole, runTwoRefusalAt); o.Classification != "refused by the service: code=6 reason=lobby_no_crossplay" {
		t.Fatalf("at the start: %q", o.Classification)
	}
	if o := timedOutFrom(t, runTwoConsole, runTwoRefusalAt.Add(time.Nanosecond)); strings.HasPrefix(o.Classification, "refused") {
		t.Fatalf("a window start one nanosecond after the refusal: %q", o.Classification)
	}
}

func TestARefusalInTheWaitIsNamedOverAStall(t *testing.T) {
	console := runTwoConsole + "2026-11-27T13:20:00.000Z info [NEVR.PERF] frame\n" // the last state change is now 10 minutes old
	if o := timedOutFrom(t, console, beforeRunTwo); o.Classification != "refused by the service: code=6 reason=lobby_no_crossplay" {
		t.Fatalf("%q", o.Classification)
	}
	if o := timedOutFrom(t, console, afterRunTwo); !strings.HasPrefix(o.Classification, "stalled since") {
		t.Fatalf("the same console without the refusal in the wait: %q", o.Classification)
	}
}

// TestAStepWithNoTimeoutKeyIsNamedAsTheDefault: an expect_log with no timeout key waits the engine's default, and the label says so.
func TestAStepWithNoTimeoutKeyIsNamedAsTheDefault(t *testing.T) {
	f := newFakeEnv(consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	o, ok := runOne(t, f, stepOf(t, KindExpectLog, "{pattern: 'to in game'}"))
	if ok || o.Result != StepFail {
		t.Fatalf("the step did not fail: %+v", o)
	}
	if o.Classification != "the step's own timeout (default) ran out while still loading (state loading level)" {
		t.Fatalf("%q", o.Classification)
	}
}

// TestTheTimeoutIsNamedAsTheSavedVariablesMakeIt: a timeout that names a saved variable is named by the value the wait used.
func TestTheTimeoutIsNamedAsTheSavedVariablesMakeIt(t *testing.T) {
	s := Step{Name: "x", Kind: KindWaitLog, Spec: map[string]any{"pattern": "a", "timeout": "${limit}"}}
	if got := timeoutWho(s, map[string]any{"limit": int64(7)}); got != "the step's own timeout (7 s) ran out" {
		t.Fatalf("%q", got)
	}
}

// TestAWaitTimeoutThatNamesASavedVariableIsNamedByTheValueTheWaitUsed: RunSteps substitutes a fire's saved variable into a later
// wait's timeout, and the label names the value that wait used, not the placeholder. save is a step-level key (scenario.go).
func TestAWaitTimeoutThatNamesASavedVariableIsNamedByTheValueTheWaitUsed(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n" +
		"  - name: set the limit\n    fire: {action: set}\n    save: {limit: wanted}\n" +
		"  - name: waits for the line\n    wait_log: {pattern: 'never', timeout: '${limit}'}\n")
	if err != nil {
		t.Fatal(err)
	}
	f := newFakeEnv(portLine + consoleOf("2026-11-27T12:41:36.000Z", "2026-11-27T12:42:06.544Z"))
	f.replies = []map[string]any{{"ok": true, "posted": true, "wanted": int64(7)}}
	out, ok := RunSteps(sc, f.env())
	if ok || len(out) != 2 || out[0].Result != StepPass || out[1].Result != StepFail {
		t.Fatalf("%+v", out)
	}
	if want := "the step's own timeout (7 s) ran out while still loading (state loading level)"; out[1].Classification != want {
		t.Fatalf("%q", out[1].Classification)
	}
}
