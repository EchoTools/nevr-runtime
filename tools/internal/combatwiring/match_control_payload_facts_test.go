package combatwiring

import (
	"strings"
	"testing"
)

// B4 stage 2: the payload's facts become the typed rules path's input through one seam, so the match-control binding never
// reads VeilNet's payload globals. These pin the seam and its source: the shared value type lives in one header, the binding
// uses it (its Sources.payload), and VeilNet's PayloadFactsForRules builds it from the globals the 'G' word already packs
// (RulesWord: the map and the driving-to-checkpoint bit) and from the pause rule ApplyPause uses.
func TestThePayloadFactsComeFromOneSeamForTheTypedRulesPath(t *testing.T) {
	t.Parallel()
	shared := code(t, "src/combat/match_control/payload_facts.h")
	if n := strings.Count(shared, "struct PayloadFacts {"); n != 1 {
		t.Errorf("payload_facts.h defines PayloadFacts %d times, want 1", n)
	}
	core := code(t, "src/combat/match_control/match_control_messages.h")
	if !strings.Contains(core, `#include "combat/match_control/payload_facts.h"`) {
		t.Error("match_control_messages.h no longer includes the shared payload facts")
	}

	bind := code(t, "src/runtime/combat/bindings/match_control_messages.cpp")
	if strings.Contains(bind, "struct PayloadFacts {") {
		t.Error("the binding defines its own PayloadFacts again; the shared type is the one the seam returns")
	}
	if !strings.Contains(bind, "using PayloadFacts = mc::PayloadFacts;") {
		t.Error("the binding no longer uses the shared PayloadFacts")
	}
	if !strings.Contains(bind, "PayloadFacts (*payload)() = nullptr;") {
		t.Error("Sources.payload no longer has the shared type")
	}

	hdr := code(t, "src/runtime/combat/combat_wiring.h")
	if !strings.Contains(hdr, "nevr_combat::match_control::PayloadFacts PayloadFactsForRules();") {
		t.Error("combat_wiring.h no longer declares PayloadFactsForRules")
	}

	src := code(t, "src/runtime/combat/veilnet.cpp")
	seam := body(t, src, "nevr_combat::match_control::PayloadFacts PayloadFactsForRules() {")
	ordered(t, "PayloadFactsForRules", seam,
		"facts.map = g_payload_map != 0;",
		"nevr_combat::payload_speed::PauseWaitsForCheckpoint(facts.map, g_payload_moved != 0, g_payload_flags);",
		"facts.drivingToCheckpoint = (g_skipping & 1) != 0;",
		"return facts;")
	if n := strings.Count(src, "PayloadFactsForRules() {"); n != 1 {
		t.Errorf("veilnet.cpp defines PayloadFactsForRules %d times, want 1", n)
	}
}
