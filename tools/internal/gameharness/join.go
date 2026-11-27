package gameharness

import (
	"fmt"
	"strings"
	"time"
)

// The invite join (a scenario's `join: invite`): before the scenario's own steps, the client waits until it has logged in,
// makes an invite through the service (tried again while the service has no free game server), resolves its code, and waits for
// the service to grant the join: the steps of a measured join that reached in game (join_test.go's fixtures name the runs). The
// create is sent only after the logged-in line: run 20261127T150834Z-invite-join sent it before that line and was answered 503,
// and the measured join 20261127T101723Z-rel-windowed-join sent it after the line and was answered 200. The steps are made here,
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
	// KindInviteCreate is the join's own step kind: it sends invite_create, reads the create's answer from the control endpoint,
	// and keeps the code (inviteCreate). It is not a kind a scenario file may use.
	KindInviteCreate = "invite_create"
	inviteCodeVar    = "invite_code"
	joinGrantedStep  = "the service granted the join"
	joinLoggedInStep = "the client is logged in"
	// joinLoggedInPattern is the game's line once the client logged in (NetGame's state change, from logging in to logged in).
	joinLoggedInPattern = `NetGame switching state \(from logging in, to logged in\)`
)

// The create's retry. The service answers a create 503 unavailable while no game server is free. Such a create is sent again every
// inviteRetryEvery while another try starts before the step's budget; while a create waits for its answer, the answers are read
// every invitePollEvery.
const (
	inviteRetryEvery = 30 * time.Second
	invitePollEvery  = time.Second
)

// JoinSteps are the steps of an invite join, in order.
func JoinSteps() []Step {
	return []Step{
		{Name: "control endpoint is up", Kind: KindWaitLog,
			Spec: map[string]any{"pattern": `\[NEVR\.SCENARIO\] control listening on 127\.0\.0\.1:\d+`}},
		{Name: joinLoggedInStep, Kind: KindWaitLog, Spec: map[string]any{"pattern": joinLoggedInPattern}},
		{Name: "invite created (fire invite_create, tried again while the pool has no free server)", Kind: KindInviteCreate,
			Spec: map[string]any{
				"action": "invite_create", "expires": inviteExpires, "experience": inviteExperience, "mode": inviteMode,
				"map": int64(inviteMap)}},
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

// inviteCreate sends invite_create and keeps the create's code once the service answers ok. The answers query gives each answer
// once, so the answers waiting before a send are read and dropped first (they are not this create's), then the send, then the wait
// for this create's answer. A 503 unavailable, which the service answers while no game server is free, is tried again every
// inviteRetryEvery while another try starts before the step's budget (its timeout, which applyWaitBudget gives it); any other answer
// fails the step at once. Each try is in the detail with its time; the code is kept out of the detail.
func (e *engine) inviteCreate(spec map[string]any) (string, error) {
	budget, err := specSeconds(spec, "timeout", defaultStateTimeout)
	if err != nil {
		return "", err
	}
	ep, err := e.controlEndpoint()
	if err != nil {
		return "", err
	}
	send := map[string]any{}
	for k, v := range spec {
		if k != "timeout" {
			send[k] = v
		}
	}
	start := e.env.Clock.Now()
	var tries []string
	for n := 1; ; n++ {
		if _, err := createAnswers(ep); err != nil { // the answers waiting before this send are not this create's
			return "", err
		}
		if _, err := e.command(KindFire, send, nil); err != nil {
			return "", err
		}
		create, err := e.awaitCreate(ep, start, budget)
		if err != nil {
			return "", err
		}
		status, result := pyStr(create["status"]), pyStr(create["result"])
		line := fmt.Sprintf("try %d at %s: status=%s result=%s", n, e.env.Clock.Now().UTC().Format(time.RFC3339), status, result)
		if msg, has := create["message"].(string); has && msg != "" {
			line += " message=" + cut(msg, detailLimit)
		}
		tries = append(tries, line)
		if create["result"] == "ok" {
			code, _ := create["code"].(string)
			e.saved[inviteCodeVar] = code
			return strings.Join(tries, "; "), nil
		}
		if !unavailable503(create) {
			return "", stepFail("invite_create answered: %s", strings.Join(tries, "; "))
		}
		elapsed := e.env.Clock.Now().Sub(start)
		if elapsed+inviteRetryEvery >= budget { // a try must start before the budget ends
			return "", stepFail("the service answered 503 unavailable on every try: %d tries over %.0f s: %s", n, elapsed.Seconds(),
				strings.Join(tries, "; "))
		}
		e.env.Clock.Sleep(inviteRetryEvery)
		if !e.alive() {
			return "", stepFail("the game exited while invite_create waited to be tried again")
		}
	}
}

// awaitCreate reads the answers until one arrives, and returns the newest. One read holds this try's answer alone: the answers before
// the send were dropped, and only one create is in flight. The wait ends when the game has exited or the step's budget has passed.
// A create sent by anything else and answered between the drain and this try's answer would be taken as this try's; the harness
// sends no other create.
func (e *engine) awaitCreate(ep Endpoint, start time.Time, budget time.Duration) (map[string]any, error) {
	for {
		creates, err := createAnswers(ep)
		if err != nil {
			return nil, err
		}
		if len(creates) > 0 {
			return creates[len(creates)-1], nil
		}
		if !e.alive() {
			return nil, stepFail("the game exited while invite_create waited for its answer")
		}
		if e.env.Clock.Now().Sub(start) >= budget {
			return nil, stepFail("no answer to invite_create within the budget (%.0f s)", budget.Seconds())
		}
		e.env.Clock.Sleep(invitePollEvery)
	}
}

// createAnswers is the create answers the control endpoint hands over now, oldest first; the endpoint gives each answer once.
func createAnswers(ep Endpoint) ([]map[string]any, error) {
	reply, err := ep.Send(map[string]any{"op": "invite_answers"})
	if err != nil {
		return nil, stepFail("%v", err)
	}
	if ok, _ := reply["ok"].(bool); !ok {
		return nil, stepFail("invite_answers failed: %s", pyStr(reply["error"]))
	}
	answers, _ := reply["answers"].([]any)
	var creates []map[string]any
	for _, a := range answers {
		if m, isMap := a.(map[string]any); isMap && m["op"] == "create" {
			creates = append(creates, m)
		}
	}
	return creates, nil
}

// unavailable503 is the answer a create gets while the service has no free game server (the status and the result are the
// answer's; a message, when there is one, is recorded in the try and not matched).
func unavailable503(create map[string]any) bool {
	return pyStr(create["status"]) == "503" && create["result"] == "unavailable"
}
