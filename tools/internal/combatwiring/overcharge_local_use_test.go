package combatwiring

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// OVERCHARGE's local use is sent from the game's use counter and the equipment record's local player index, not from a heal marker
// (reports/overcharge-use-source.md). Native tests cannot reach it (it reads game memory), so these pin the source: that no guess is
// sent, that the use is recorded for the cone, and that its debt row is written at the site.

func TestTheLocalUseIsNotSentWithoutALocalPlayerIndex(t *testing.T) {
	src := code(t, "src/runtime/combat/combat.cpp")
	notice := body(t, src, "void NoticeLocalUse() {")
	idx := strings.Index(notice, "if (index == kNoPlayerIndex) {")
	hold := strings.Index(notice, "g_localPending = true;")
	if idx < 0 || hold < 0 || idx > hold {
		t.Fatalf("NoticeLocalUse no longer refuses an unset index before it holds the use:\n%s", notice)
	}
	if !strings.Contains(notice, "RecordClientUse(") {
		t.Error("NoticeLocalUse no longer records the use the link cone reads")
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
			t.Errorf("combat.cpp lacks %q beside the local use's constant seconds", want)
		}
	}
}
