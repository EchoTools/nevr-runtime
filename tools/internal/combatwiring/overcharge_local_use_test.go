package combatwiring

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// OVERCHARGE's local use is sent from the game's ability cooldown node for the local player (src/combat/item_use/cooldown_node_use.h),
// not from a heal marker or the heal bubble's activation. The decision is native-tested (test_cooldown_node_use_rules); these pin its use
// at the site: that a refused decision is never sent, that the use is recorded for the cone, and that its debt row is written at the site.

func TestTheLocalUseIsNotSentWithoutALocalPlayerIndex(t *testing.T) {
	src := code(t, "src/runtime/combat/combat.cpp")
	notice := body(t, src, "void NoticeLocalUse() {")
	idx := strings.Index(notice, "if (decision.refusal != cn::Refusal::kNone) {")
	hold := strings.Index(notice, "g_localPending = true;")
	if idx < 0 || hold < 0 || idx > hold {
		t.Fatalf("NoticeLocalUse no longer refuses a use the activation's decision refused before it holds the use:\n%s", notice)
	}
	if !strings.Contains(notice, "RecordClientUse(") {
		t.Error("NoticeLocalUse no longer records the use the link cone reads")
	}
	if !strings.Contains(code(t, "src/runtime/combat/combat.cpp"), "cooldown_node::ReplacesStored(g_nodeCall->decision, decision)") {
		t.Error("the activation sink no longer keeps a use over a later refusal")
	}
	if !strings.Contains(notice, "g_localServer") {
		t.Error("NoticeLocalUse no longer stays off the server")
	}
}

func TestTheLocalUseDebtRowIsAtItsSite(t *testing.T) {
	b, err := os.ReadFile(filepath.Join(root(t), "src/runtime/combat/combat.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	raw := string(b)
	for _, want := range []string{"DEBT (ADR 0051 rule 5), five fields.", "debt   --", "rule   --", "why    --", "owner  --", "ends   --"} {
		if !strings.Contains(raw, want) {
			t.Errorf("combat.cpp lacks %q beside the local use's decision", want)
		}
	}
}

// The cooldown node's one observer serves POWER BOOST, UMBRAL VEIL and POINT (ADR 0039): it installs once, when the item-use relay or
// OVERCHARGE starts, a veil or point use goes to the relay and never to the OVERCHARGE message, and the frame takes the node's call
// before it checks whether the OVERCHARGE rules are wired.
func TestTheCooldownNodeObserverServesTheVeilAndThePointToo(t *testing.T) {
	src := code(t, "src/runtime/combat/combat.cpp")
	if n := exactLineCount(src, "if (itemUse || overcharge) overcharge_cutover::StartLocalUse(isServer, gameBase);"); n != 1 {
		t.Errorf("combat.cpp starts the cooldown node observer %d times from the veil or overcharge groups, want 1", n)
	}
	if n := strings.Count(src, "cooldown_node_bind::Install("); n != 1 {
		t.Errorf("combat.cpp installs the cooldown node observer in %d places, want 1 (ADR 0039: one owner)", n)
	}
	notice := body(t, src, "void NoticeLocalUse() {")
	ordered(t, "NoticeLocalUse", notice, "decision.ability != cn::Ability::kOvercharge", "item_use_cutover::NoteLocalUse(",
		"if (!g_wanted) {", "g_localPending = true;")
	if !strings.Contains(src, "  NoticeLocalUse();\n  if (!g_wanted) return;\n") {
		t.Error("overcharge_cutover::OnFrame no longer takes the node's call before it checks that the OVERCHARGE rules are wired")
	}
}
