package gameharness

import "fmt"

// The invite join (a scenario's `join: invite`): before the scenario's own steps, the client waits until it has logged in,
// makes an invite through the service, reads the code from the service's answer, resolves it, and waits for the service to
// grant the join: the steps of a measured join that reached in game (join_test.go's fixtures name the runs). The create is
// sent only after the logged-in line: run 20261127T150834Z-invite-join sent it before that line and was answered 503, and
// the measured join 20261127T101723Z-rel-windowed-join sent it after the line and was answered 200. The steps are made here,
// not read from a scenario file, so the files the Python runner reads stay as they are.

// The invite create's arguments, those of that join.
const (
	inviteExpires    = "3 HOURS"
	inviteExperience = "combat"
	inviteMode       = "capture"
	inviteMap        = 1
)

// Names of the join's steps and the variable the code is kept in.
const (
	// KindInviteCode is the join's own step kind: it asks the control endpoint for the invite answers and keeps the create's
	// code. It is not a kind a scenario file may use.
	KindInviteCode   = "invite_code"
	inviteCodeVar    = "invite_code"
	joinGrantedStep  = "the service granted the join"
	joinLoggedInStep = "the client is logged in"
	// joinLoggedInPattern is the game's line once the client logged in (NetGame's state change, from logging in to logged in).
	joinLoggedInPattern = `NetGame switching state \(from logging in, to logged in\)`
)

// JoinSteps are the steps of an invite join, in order.
func JoinSteps() []Step {
	return []Step{
		{Name: "control endpoint is up", Kind: KindWaitLog,
			Spec: map[string]any{"pattern": `\[NEVR\.SCENARIO\] control listening on 127\.0\.0\.1:\d+`}},
		{Name: joinLoggedInStep, Kind: KindWaitLog, Spec: map[string]any{"pattern": joinLoggedInPattern}},
		{Name: "invite created (fire invite_create)", Kind: KindFire, Spec: map[string]any{
			"action": "invite_create", "expires": inviteExpires, "experience": inviteExperience, "mode": inviteMode,
			"map": int64(inviteMap)}},
		{Name: "the service answered the create", Kind: KindWaitLog, Spec: map[string]any{"pattern": `\[NEVR\.INVITE\] answer op=create`}},
		{Name: "the create's code", Kind: KindInviteCode, Spec: map[string]any{}},
		{Name: "code resolved (fire invite_resolve)", Kind: KindFire,
			Spec: map[string]any{"action": "invite_resolve", "code": "${" + inviteCodeVar + "}"}},
		{Name: joinGrantedStep, Kind: KindExpectLog, Spec: map[string]any{"pattern": `\[NEVR\.WS\] lobby session success`},
			Diagnose: []string{`\[NEVR\.WS\] lobby session failure`}},
	}
}

// WithJoin is the scenario with its join's steps before its own, when it declares one.
func WithJoin(sc Scenario) Scenario {
	if sc.Join == JoinInvite {
		sc.Steps = append(JoinSteps(), sc.Steps...)
	}
	return sc
}

// inviteCode asks for the invite answers and keeps the last create answer's code; an answer other than ok fails the step,
// naming invite_create, its status and its result. The code itself is kept out of the step's detail.
func (e *engine) inviteCode() (string, error) {
	ep, err := e.controlEndpoint()
	if err != nil {
		return "", err
	}
	reply, err := ep.Send(map[string]any{"op": "invite_answers"})
	if err != nil {
		return "", stepFail("%v", err)
	}
	if ok, _ := reply["ok"].(bool); !ok {
		return "", stepFail("invite_answers failed: %s", pyStr(reply["error"]))
	}
	answers, _ := reply["answers"].([]any)
	var create map[string]any
	for _, a := range answers {
		if m, isMap := a.(map[string]any); isMap && m["op"] == "create" {
			create = m
		}
	}
	if create == nil {
		return "", stepFail("invite_create has no answer among the invite answers")
	}
	answer := fmt.Sprintf("invite_create answered status=%s result=%s", pyStr(create["status"]), pyStr(create["result"]))
	code, _ := create["code"].(string)
	if create["result"] != "ok" {
		return "", stepFail("%s", answer)
	}
	e.saved[inviteCodeVar] = code
	return answer, nil
}
