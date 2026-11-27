package gameharness

import (
	"os"
	"strings"
	"testing"
)

// The U5 scenario (#2875) reads the client's own tac-mod record before and after a selection. Its shape is pinned here: an invite
// join, two local reads with their labels, the select of UMBRAL VEIL, and an expect for the after-line the probe writes.
func TestTheU5LocalEquipmentScenarioReadsBeforeAndAfterTheSelection(t *testing.T) {
	src, err := os.ReadFile("../../scenario/scenarios/u5_local_equipment.yaml")
	if err != nil {
		t.Fatalf("read the U5 scenario: %v", err)
	}
	sc, err := ParseScenario(string(src))
	if err != nil {
		t.Fatalf("ParseScenario: %v", err)
	}
	if sc.Join != JoinInvite {
		t.Fatalf("join = %q, want %q", sc.Join, JoinInvite)
	}
	var reads, selects []Step
	var expect string
	for _, st := range sc.Steps {
		switch {
		case st.Kind == KindOp && st.Spec["name"] == "read_local_equip":
			reads = append(reads, st)
		case st.Kind == KindOp && st.Spec["name"] == "select_tac_mod":
			selects = append(selects, st)
		case st.Kind == KindExpectLog:
			expect = strings.TrimSpace(anyString(st.Spec["pattern"]))
		}
	}
	if len(reads) != 2 || reads[0].Spec["phase"] != "before" || reads[1].Spec["phase"] != "after" {
		t.Fatalf("local reads = %v, want one before and one after the selection", reads)
	}
	if len(selects) != 1 || selects[0].Spec["symbol"] != "0xe32dc7c9d4804fb5" {
		t.Fatalf("selects = %v, want one select_tac_mod for UMBRAL VEIL", selects)
	}
	if !strings.Contains(expect, "phase=after tac_mod=0xe32dc7c9d4804fb5 source=local record") {
		t.Fatalf("expect = %q, want the after-line the probe writes for UMBRAL VEIL", expect)
	}
}

func anyString(v any) string {
	s, _ := v.(string)
	return s
}
