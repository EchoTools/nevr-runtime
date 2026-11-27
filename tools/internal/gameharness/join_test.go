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
	// unavailableAnswerLine is the same line for a 503 (20261127T130452Z-b1-pm-veilon2 game-log.jsonl).
	unavailableAnswerLine = "2026-11-27T13:05:59.108Z warn [NEVR.INVITE] answer op=create status=503 latency_ms=154 result=unavailable\n"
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
	f.replies = []map[string]any{postedReply(), answers, postedReply()}
	f.onSleep = func(int) { f.console.text += joinedLine + "NetGame switching state (from loading level, to in game)\n" }
	out, ok := RunSteps(joinedScenario(), f.env())
	if !ok {
		t.Fatalf("%+v", out)
	}
	var ops []string
	for _, c := range f.sent {
		ops = append(ops, fmt.Sprint(c["op"], " ", c["action"], " ", c["code"]))
	}
	want := []string{"fire invite_create <nil>", "invite_answers <nil> <nil>", "fire invite_resolve " + joinCode}
	if strings.Join(ops, "|") != strings.Join(want, "|") {
		t.Fatalf("sent %v, want %v", ops, want)
	}
	create := f.sent[0]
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

func TestAnInviteCreateTheServiceAnswers503IsRedNamingInviteCreateAndThe503(t *testing.T) {
	f := newFakeEnv(portLine + loggedInLine + unavailableAnswerLine)
	f.replies = []map[string]any{postedReply(), answersReply(unavailableCreateAnswer())}
	out, ok := RunSteps(joinedScenario(), f.env())
	failed := failedOutcome(out)
	if ok || failed == nil || !strings.Contains(failed.Detail, "invite_create") || !strings.Contains(failed.Detail, "status=503") ||
		!strings.Contains(failed.Detail, "unavailable") {
		t.Fatalf("%+v", out)
	}
	for _, c := range f.sent {
		if c["action"] == "invite_resolve" {
			t.Errorf("a code was resolved after the create failed: %v", c)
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
	f.replies = []map[string]any{postedReply(), answersReply(okCreateAnswer()), postedReply()}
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
	for name, reply := range map[string]map[string]any{
		"no create answer": {"ok": true, "answers": []any{}},
		"a refused query":  {"ok": false, "error": "the invite service is off"},
	} {
		f := newFakeEnv(portLine + loggedInLine + createAnswerLine)
		f.replies = []map[string]any{postedReply(), reply}
		out, ok := RunSteps(joinedScenario(), f.env())
		failed := failedOutcome(out)
		if ok || failed == nil || failed.Name != "the create's code" {
			t.Errorf("%s: %+v", name, out)
		}
		if e, _ := reply["error"].(string); failed != nil && e != "" && !strings.Contains(failed.Detail, e) {
			t.Errorf("%s: the failure does not name the endpoint's error: %q", name, failed.Detail)
		}
	}
}

func TestTheCodeStepIsRedWhenTheEndpointCannotBeReachedOrDoesNotAnswer(t *testing.T) {
	code := Scenario{Name: "t", Steps: []Step{{Name: "the create's code", Kind: KindInviteCode, Spec: map[string]any{}}}}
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
