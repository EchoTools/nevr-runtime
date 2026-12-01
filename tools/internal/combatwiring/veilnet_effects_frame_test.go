package combatwiring

import (
	"strings"
	"testing"
)

// B4 stage 1: VeilNet's rules effects (LOADOUTS, SERIES-10 ONLY, PAUSE with the map switch it carries, the payload rules and
// the station cells) run from the game-loop frame, not from the receive hook, which was their only home and which B4 removes. These pin the wiring: the frame calls the seam once, the seam calls each applier in
// order after its started guard, and Hooked_recvfrom calls none of them. The appliers touch game memory and Windows threads,
// so no native test reaches their work; this check is what keeps the ownership where the change put it.
func TestVeilnetRulesEffectsRunOnTheFrameNotOnTheReceiveHook(t *testing.T) {
	t.Parallel()
	tick := code(t, "src/runtime/frame/tick.cpp")
	call := "if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat::veilnet::ApplyRulesEffects();"
	if n := exactLineCount(tick, call); n != 1 {
		t.Errorf("tick.cpp has the line %q %d times, want 1", call, n)
	}

	src := code(t, "src/runtime/combat/veilnet.cpp")
	seam := body(t, src, "void ApplyRulesEffects() {")
	ordered(t, "ApplyRulesEffects", seam,
		"if (!g_hooked) return;",
		"ApplyClassic();",
		"ApplyChassisRule();",
		"ApplyPause();",
		"ApplyPayload();",
		"RefreshStations();")

	recv := body(t, src, "int WSAAPI Hooked_recvfrom(")
	for _, gone := range []string{"ApplyClassic();", "ApplyChassisRule();", "ApplyPause();", "ApplyPayload();", "RefreshStations();"} {
		if n := strings.Count(recv, gone); n != 0 {
			t.Errorf("Hooked_recvfrom calls %q %d times, want 0 (the effects run on the frame)", gone, n)
		}
	}
	if n := strings.Count(src, "void ApplyRulesEffects() {"); n != 1 {
		t.Errorf("veilnet.cpp defines ApplyRulesEffects %d times, want 1", n)
	}

	hdr := code(t, "src/runtime/combat/combat_wiring.h")
	if !strings.Contains(hdr, "void ApplyRulesEffects();") {
		t.Error("combat_wiring.h no longer declares ApplyRulesEffects")
	}
}
