package gameharness

import (
	"encoding/json"
	"fmt"
	"strings"
	"testing"
)

// Fixtures from three's runs (nevr-runtime-work/nevr-runtime-three/runs/<run>/evidence), each as it is written there: a game-log
// record's ts, level and msg, in the console's "<ts> <level> <msg>" form.
const (
	// createAnswerLine is the runtime's line once the service answered the create (20261127T101723Z-rel-windowed-join game-log.jsonl).
	createAnswerLine = "2026-11-27T10:18:30.403Z info [NEVR.INVITE] answer op=create status=200 latency_ms=167 result=ok\n"
	// joinedLine is the bridge's line once the join was granted (20261127T101723Z-rel-windowed-join game-log.jsonl).
	joinedLine = "2026-11-27T10:19:55.215Z info [NEVR.WS] lobby session success conn=2 lobby=2C57345E-BCF0-4857-B180-3349ADA01884 group=C67FA242-31D8-4CB1-937A-AD6763343E21 party_id=none party_size=0 party_leader=no last_request=join last_request_age_ms=202 request_outstanding=yes\n"
	// loggedInLine is the game's line once the client logged in, before the create that measured join sent
	// (20261127T101723Z-rel-windowed-join game-log.jsonl).
	loggedInLine = "2026-11-27T10:18:29.985Z info [EVR] [NETGAME] NetGame switching state (from logging in, to logged in)\n"
	// joinCode is the code the create answered with (20261127T101723Z-rel-windowed-join control-log.jsonl).
	joinCode = "WGJ4Z"
	// unavailableStatus is the 503 answer's status (20261127T130452Z-b1-pm-veilon2 control-log.jsonl).
	unavailableStatus = "503"
)

// postedReply is a fire's reply (every fire in the control logs above).
func postedReply() map[string]any { return map[string]any{"ok": true, "posted": true, "user": ""} }

// answersReply is invite_answers' reply holding one create answer.
func answersReply(answer map[string]any) map[string]any {
	return map[string]any{"ok": true, "answers": []any{answer}}
}

// okCreateAnswer is the 200 answer of 20261127T101723Z-rel-windowed-join control-log.jsonl.
func okCreateAnswer() map[string]any {
	return map[string]any{"code": joinCode, "expires": "EXPIRES: 13:18 UTC", "match_id": "2c57345e-bcf0-4857-b180-3349ada01884",
		"op": "create", "result": "ok", "sent": true, "status": json.Number("200"), "via_status": false}
}

// unavailableCreateAnswer is the 503 answer of 20261127T130452Z-b1-pm-veilon2 control-log.jsonl.
func unavailableCreateAnswer() map[string]any {
	return map[string]any{"op": "create", "result": "unavailable", "sent": true, "status": json.Number(unavailableStatus), "via_status": false}
}

// joinedScenario is the join steps before one step of the scenario's own.
func joinedScenario() Scenario {
	own := Step{Name: "client is in game", Kind: KindWaitLog, Spec: map[string]any{"pattern": "to in game", "timeout": int64(0)}}
	return Scenario{Name: "t", Join: JoinInvite, Steps: append(JoinSteps(), own)}
}

func TestAnInviteJoinCreatesReadsTheCodeResolvesItAndWaitsForTheGrantBeforeTheScenariosSteps(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine + createAnswerLine)
	answers := answersReply(okCreateAnswer())
	// a later answer of another op is not the create's
	answers["answers"] = append(answers["answers"].([]any), map[string]any{"op": "resolve", "result": "ok", "sent": true, "status": json.Number("200")})
	f.replies = []map[string]any{noAnswersReply(), postedReply(), answers, postedReply()}
	f.onSleep = func(int) { f.console.text += joinedLine + "NetGame switching state (from loading level, to in game)\n" }
	out, ok := RunSteps(joinedScenario(), f.env())
	if !ok {
		t.Fatalf("%+v", out)
	}
	var ops []string
	for _, c := range f.sent {
		ops = append(ops, fmt.Sprint(c["op"], " ", c["action"], " ", c["code"]))
	}
	want := []string{"invite_answers <nil> <nil>", "fire invite_create <nil>", "invite_answers <nil> <nil>", "fire invite_resolve " + joinCode}
	if strings.Join(ops, "|") != strings.Join(want, "|") {
		t.Fatalf("sent %v, want %v", ops, want)
	}
	create := f.sent[1] // the answers query comes first
	if create["expires"] != inviteExpires || create["experience"] != inviteExperience || create["mode"] != inviteMode || create["map"] != int64(inviteMap) {
		t.Errorf("create %v", create)
	}
	for _, o := range out {
		if strings.Contains(o.Detail, joinCode) {
			t.Errorf("the code is in a step's detail: %+v", o)
		}
	}
	if last := out[len(out)-1]; last.Name != "client is in game" || last.Result != StepPass {
		t.Errorf("the scenario's own step after the join: %+v", last)
	}
}

// TestAnInviteCreateRefusedIsRedAtOnce: a create the service refuses is not sent again: a limit, and an unavailable answer that is
// not the 503 the pool gives.
func TestAnInviteCreateRefusedIsRedAtOnce(t *testing.T) {
	limited := map[string]any{"op": "create", "result": "limit", "sent": true, "status": json.Number("429"), "via_status": false}
	other := map[string]any{"op": "create", "result": "unavailable", "sent": true, "status": json.Number("400"), "via_status": false}
	for name, answer := range map[string]map[string]any{"a limit": limited, "a 400 unavailable": other} {
		f := newFakeEnv(portLine + loggedInLine)
		f.replies = []map[string]any{noAnswersReply(), postedReply(), answersOf(answer)}
		out, ok := RunSteps(joinWithCreateBudget(t, 120), f.env())
		idx := createStepIndex()
		if ok || out[idx].Result != StepFail || !strings.Contains(out[idx].Detail, "invite_create answered") {
			t.Fatalf("%s: %+v", name, out[idx])
		}
		if n := createsSent(f); n != 1 {
			t.Errorf("%s: %d creates sent, want 1", name, n)
		}
	}
}

// TestTheInviteCreateIsNotSentBeforeTheClientLoggedIn: run 20261127T150834Z-invite-join sent the create before the client had
// logged in, and the service answered 503. With no logged-in line the join waits for one and sends no create; the game's exit
// (the alive flag at the third poll) ends the login step red. The replies are queued so that a create sent without the login
// step gets its answers and the test reports that create.
func TestTheInviteCreateIsNotSentBeforeTheClientLoggedIn(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{postedReply(), answersReply(okCreateAnswer()), postedReply()}
	f.onSleep = func(n int) {
		if n == 3 {
			f.alive = false
		}
	}
	out, ok := RunSteps(joinedScenario(), f.env())
	for _, c := range f.sent {
		if c["action"] == "invite_create" {
			t.Errorf("the create went out before the client logged in: %v", c)
		}
	}
	failed := failedOutcome(out)
	if ok || failed == nil || failed.Name != joinLoggedInStep {
		t.Fatalf("%+v", out)
	}
}

func TestAJoinTheServiceRefusesIsRedNamingTheRefusal(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine + createAnswerLine)
	f.replies = []map[string]any{noAnswersReply(), postedReply(), answersReply(okCreateAnswer()), postedReply()}
	f.onSleep = func(n int) {
		if n == 1 {
			f.console.text += runTwoRefusal + "\n" // run 2's refusal (game-harness run 20261127T130631Z-invite console.log)
		}
	}
	f.now = beforeRunTwo
	out, ok := RunSteps(joinedScenario(), f.env())
	failed := failedOutcome(out)
	if ok || failed == nil || failed.Name != joinGrantedStep || !strings.Contains(failed.Detail, "lobby session failure") ||
		!strings.Contains(failed.Detail, "reason=lobby_no_crossplay") {
		t.Fatalf("%+v", out)
	}
}

func TestInviteAnswersWithNoCreateOrARefusedQueryAreRed(t *testing.T) {
	for name, tc := range map[string]struct {
		replies []map[string]any
		detail  string
	}{
		// the create is sent, and no create answer ever comes: the wait ends at the step's budget
		"no create answer": {[]map[string]any{noAnswersReply(), postedReply(), noAnswersReply()}, "no answer to invite_create"},
		// the endpoint refuses the answers query: its error is named
		"a refused query": {[]map[string]any{{"ok": false, "error": "the invite service is off"}}, "the invite service is off"},
	} {
		f := newFakeEnv(portLine + loggedInLine)
		f.replies = tc.replies
		out, ok := RunSteps(joinedScenario(), f.env())
		failed := failedOutcome(out)
		if ok || failed == nil || failed.Name != joinCreateStepName() || !strings.Contains(failed.Detail, tc.detail) {
			t.Errorf("%s: %+v", name, out)
		}
	}
}

func TestTheCodeStepIsRedWhenTheEndpointCannotBeReachedOrDoesNotAnswer(t *testing.T) {
	code := Scenario{Name: "t", Steps: []Step{{Name: "invite created", Kind: KindInviteCreate, Spec: map[string]any{"action": "invite_create"}}}}
	noPort := newFakeEnv("")
	if out, ok := RunSteps(code, noPort.env()); ok || !strings.Contains(out[0].Detail, "never logged its port") {
		t.Errorf("no endpoint: %+v", out)
	}
	silent := newFakeEnv(portLine) // no reply queued: Send errors
	if out, ok := RunSteps(code, silent.env()); ok || !strings.Contains(out[0].Detail, "no reply queued") {
		t.Errorf("no answer: %+v", out)
	}
}

func TestAScenarioWithoutAJoinGetsNoJoinSteps(t *testing.T) {
	sc := Scenario{Name: "t", Steps: []Step{{Name: "own", Kind: KindWaitLog, Spec: map[string]any{"pattern": "x"}}}}
	if got := WithJoin(sc); len(got.Steps) != 1 || got.Steps[0].Name != "own" {
		t.Fatalf("%+v", got.Steps)
	}
	sc.Join = JoinInvite
	if got := WithJoin(sc); len(got.Steps) != len(JoinSteps())+1 || got.Steps[len(got.Steps)-1].Name != "own" {
		t.Fatalf("%+v", got.Steps)
	}
}

func failedOutcome(out []StepOutcome) *StepOutcome {
	for i := range out {
		if out[i].Result == StepFail {
			return &out[i]
		}
	}
	return nil
}

// noAnswersReply is invite_answers' reply before any create was answered.
func noAnswersReply() map[string]any { return answersOf() }

// answersOf is invite_answers' reply holding the given create answers, oldest first.
func answersOf(creates ...map[string]any) map[string]any {
	list := make([]any, 0, len(creates))
	for _, c := range creates {
		list = append(list, c)
	}
	return map[string]any{"ok": true, "answers": list}
}

// busyCreateAnswer is a 503 unavailable whose message the service gave (via_status: the status decided the result).
func busyCreateAnswer() map[string]any {
	return map[string]any{"op": "create", "result": "unavailable", "sent": true, "status": json.Number("503"), "via_status": true,
		"message": "service is busy"}
}

// createStepIndex is the join's create step's position among JoinSteps.
func createStepIndex() int {
	for i, s := range JoinSteps() {
		if s.Kind == KindInviteCreate {
			return i
		}
	}
	return -1
}

// joinCreateStepName is the join's create step's name.
func joinCreateStepName() string { return JoinSteps()[createStepIndex()].Name }

// joinWithCreateBudget is the join's steps with the create's wait budget set to seconds (applyWaitBudget gives it), and nothing after.
func joinWithCreateBudget(t *testing.T, seconds int64) Scenario {
	t.Helper()
	steps := JoinSteps()
	steps[createStepIndex()].Spec["timeout"] = seconds
	return Scenario{Name: "t", Join: JoinInvite, Steps: steps}
}

// createsSent counts the invite creates the fake endpoint was sent.
func createsSent(f *fakeEnv) int {
	n := 0
	for _, c := range f.sent {
		if c["action"] == "invite_create" {
			n++
		}
	}
	return n
}

// The answers query gives each answer once: a try's replies are the drain before its send (empty), the fire, and the answer that
// comes back with the poll.

// TestTheInviteCreateIsTriedAgainWhileThePoolHasNoFreeServer: two unavailable answers, then the create's answer (ok), each try 30 s
// after the last; the first answer carries the service's message, the second has none.
func TestTheInviteCreateIsTriedAgainWhileThePoolHasNoFreeServer(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine)
	f.replies = []map[string]any{
		noAnswersReply(), postedReply(), answersOf(busyCreateAnswer()), // try 1
		noAnswersReply(), postedReply(), answersOf(unavailableCreateAnswer()), // try 2
		noAnswersReply(), postedReply(), answersOf(okCreateAnswer()), // try 3
		postedReply(), // the resolve
	}
	out, _ := RunSteps(joinWithCreateBudget(t, 120), f.env())
	idx := createStepIndex()
	if out[idx].Result != StepPass {
		t.Fatalf("%+v", out[idx])
	}
	if n := createsSent(f); n != 3 {
		t.Errorf("%d creates sent, want 3", n)
	}
	for _, want := range []string{"try 1 at", "try 2 at", "try 3 at", "status=200 result=ok", "message=service is busy"} {
		if !strings.Contains(out[idx].Detail, want) {
			t.Errorf("the detail %q lacks %q", out[idx].Detail, want)
		}
	}
	if out[idx].Seconds < 60 {
		t.Errorf("the tries took %v s, want the two retry waits of 30 s", out[idx].Seconds)
	}
	if strings.Contains(out[idx].Detail, joinCode) {
		t.Errorf("the code is in the detail: %q", out[idx].Detail)
	}
}

// TestTheRetryEndsAtTheBudgetWhenNoTryCanStartBeforeIt: with a 90 s budget the tries start at 0, 30 and 60 s; after the third
// unavailable answer no try can start before 90 s, so the step is red, names the tries, and nothing is resolved.
func TestTheRetryEndsAtTheBudgetWhenNoTryCanStartBeforeIt(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine)
	f.replies = []map[string]any{
		noAnswersReply(), postedReply(), answersOf(unavailableCreateAnswer()),
		noAnswersReply(), postedReply(), answersOf(unavailableCreateAnswer()),
		noAnswersReply(), postedReply(), answersOf(unavailableCreateAnswer()),
	}
	out, ok := RunSteps(joinWithCreateBudget(t, 90), f.env())
	idx := createStepIndex()
	if ok || out[idx].Result != StepFail {
		t.Fatalf("%+v", out[idx])
	}
	if !strings.Contains(out[idx].Detail, "the service answered 503 unavailable on every try: 3 tries over 60 s") {
		t.Errorf("%q", out[idx].Detail)
	}
	if n := createsSent(f); n != 3 {
		t.Errorf("%d creates sent, want 3", n)
	}
	for _, c := range f.sent {
		if c["action"] == "invite_resolve" {
			t.Errorf("a code was resolved after every try was unavailable: %v", c)
		}
	}
}

// opEndpoint answers invite_answers from answers and every other op from fires, each queue handed out in order (the last reply
// repeats). The positional fake cannot model the answers query, which gives each answer once.
type opEndpoint struct {
	f       *fakeEnv
	answers []map[string]any
	fires   []map[string]any
}

// Send records the command and returns the next reply of its op's queue.
func (o *opEndpoint) Send(command map[string]any) (map[string]any, error) {
	o.f.sent = append(o.f.sent, command)
	q := &o.fires
	if command["op"] == "invite_answers" {
		q = &o.answers
	}
	if len(*q) == 0 {
		return nil, fmt.Errorf("no reply queued")
	}
	reply := (*q)[0]
	if len(*q) > 1 {
		*q = (*q)[1:]
	}
	return reply, nil
}

// TestAStaleAnswerIsNotTakenForThisCreate: an answer that waits before the first send is not this create's; the answers query
// drops it, the create's own answer is the one taken, and the stale 503 is not a try. The fake answers by op, so the answers query
// cannot consume the fire's reply.
func TestAStaleAnswerIsNotTakenForThisCreate(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine)
	ep := &opEndpoint{f: f,
		answers: []map[string]any{answersOf(unavailableCreateAnswer()), answersOf(okCreateAnswer())},
		fires:   []map[string]any{postedReply(), postedReply()}}
	env := f.env()
	env.Dial = func(int) (Endpoint, error) { return ep, nil }
	out, _ := RunSteps(joinWithCreateBudget(t, 120), env)
	idx := createStepIndex()
	if out[idx].Result != StepPass || createsSent(f) != 1 {
		t.Fatalf("%+v (%d creates)", out[idx], createsSent(f))
	}
	if !strings.Contains(out[idx].Detail, "try 1 at") || strings.Contains(out[idx].Detail, "try 2 at") {
		t.Errorf("the detail %q: want one try", out[idx].Detail)
	}
}

// TestTheGameExitingBetweenTriesEndsTheStep: when the game exits during the wait before a retry, the step is red and says so.
func TestTheGameExitingBetweenTriesEndsTheStep(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine)
	f.replies = []map[string]any{noAnswersReply(), postedReply(), answersOf(unavailableCreateAnswer())}
	f.onSleep = func(int) { f.alive = false }
	out, ok := RunSteps(joinWithCreateBudget(t, 120), f.env())
	idx := createStepIndex()
	if ok || out[idx].Result != StepFail || !strings.Contains(out[idx].Detail, "the game exited while invite_create waited to be tried again") {
		t.Fatalf("%+v", out[idx])
	}
	if n := createsSent(f); n != 1 {
		t.Errorf("%d creates sent, want 1", n)
	}
}
