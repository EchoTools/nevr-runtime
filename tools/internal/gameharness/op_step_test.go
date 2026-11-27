package gameharness

import (
	"strings"
	"testing"
)

// The op step kind (#2875, B1 harness): a step that sends one named control op with its fields. The op is the step's name,
// its other keys are the op's fields, and a refused op is red, naming it. A scenario needs it to reach the control endpoint's
// own ops (select_tac_mod is one), which a fire step cannot send (it sends a fire action).

func TestAnOpStepParsesItsNameAndFields(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    op: {name: select_tac_mod, symbol: \"0xe32dc7c9d4804fb5\"}\n")
	if err != nil {
		t.Fatalf("ParseScenario: %v", err)
	}
	st := sc.Steps[0]
	if st.Kind != KindOp {
		t.Fatalf("kind = %q, want %q", st.Kind, KindOp)
	}
	if st.Spec["name"] != "select_tac_mod" || st.Spec["symbol"] != "0xe32dc7c9d4804fb5" {
		t.Fatalf("spec = %v, want the op's name and its symbol", st.Spec)
	}
}

func TestAnOpStepSendsTheNamedOpWithItsFieldsAndNoName(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{{"ok": true}}
	o, ok := runOne(t, f, stepOf(t, "op", `{name: select_tac_mod, symbol: "0xe32dc7c9d4804fb5"}`))
	if !ok {
		t.Fatalf("an accepted op is a pass: %+v", o)
	}
	if len(f.sent) != 1 {
		t.Fatalf("sent %d commands, want 1: %v", len(f.sent), f.sent)
	}
	got := f.sent[0]
	if got["op"] != "select_tac_mod" || got["symbol"] != "0xe32dc7c9d4804fb5" {
		t.Fatalf("sent %v, want the op select_tac_mod with its symbol", got)
	}
	if _, has := got["name"]; has {
		t.Fatalf("sent %v: the name is the op, not a field of it", got)
	}
}

func TestARefusedOpIsRedNamingIt(t *testing.T) {
	f := newFakeEnv(portLine)
	f.replies = []map[string]any{{"ok": false, "error": "no local player's record"}}
	o, ok := runOne(t, f, stepOf(t, "op", `{name: select_tac_mod, symbol: "0x1"}`))
	if ok || o.Detail != "select_tac_mod failed: no local player's record" {
		t.Fatalf("a refused op: ok=%v detail=%q, want red naming select_tac_mod and the reply's error", ok, o.Detail)
	}
}

func TestAnOpWithoutANameIsRedBeforeAnySend(t *testing.T) {
	f := newFakeEnv(portLine)
	o, ok := runOne(t, f, stepOf(t, "op", `{symbol: "0x1"}`))
	if ok || !strings.Contains(o.Detail, "needs a name") {
		t.Fatalf("an op with no name: ok=%v detail=%q, want red saying it needs a name", ok, o.Detail)
	}
	if len(f.sent) != 0 {
		t.Fatalf("an op with no name sent %v", f.sent)
	}
}

func TestAnOpStepHasNoValueToMakeImpossible(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    op: {name: select_tac_mod, symbol: \"0x1\"}\n")
	if err != nil {
		t.Fatalf("ParseScenario: %v", err)
	}
	if _, err := MustFailScenario(sc, 0, ModeAllLiterals); err == nil || !strings.Contains(err.Error(), "expects nothing of the game") {
		t.Fatalf("a must-fail copy of an op step: err = %v, want the action-step refusal (as for fire and inject)", err)
	}
}
