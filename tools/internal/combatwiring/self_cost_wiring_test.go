package combatwiring

import (
	"strings"
	"testing"
)

// OVERCHARGE's self-cost (the unit reviewed as a2bd645ea): combat.cpp's TickSelfCost ticks the clock from OnFrame, and the safeguard against the
// damageable system the apply path noted going stale is its out-of-match clear. The system belongs to the match's level, and the game rebuilds it
// between matches; the step's guard cannot tell a freed system from a live one, so the clear is what keeps a tick from reading one from a level
// that ended. Each line is compared whole, the clear is required inside the `!NetGameInGame()` block (body() scopes it, as dronekill_test.go
// does), and that block must precede the clock's Tick in the same function, so a deleted clear, one moved out of its guard, or one moved after
// the Tick fails.
func TestTheSelfCostTicksFromOnFrameAndForgetsTheSystemOutOfAMatch(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	for _, line := range []string{
		"if (!NetGameInGame()) {",
		"binding_apply_damage_pass::g_last_system.store(nullptr, std::memory_order_release);",
		"if (binding_apply_damage_pass::t_apply.inApply) return;",
		"TickSelfCost(messages);",
	} {
		if n := exactLineCount(src, line); n != 1 {
			t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
		}
	}
	const guard = "if (!NetGameInGame()) {"
	const clear = "binding_apply_damage_pass::g_last_system.store(nullptr, std::memory_order_release);"
	const tick = "g_selfCost.Tick("
	atClear, atTick := strings.Index(src, clear), strings.Index(src, tick)
	if atClear < 0 || atTick < 0 || atClear > atTick {
		t.Errorf("the out-of-match clear (at %d) must sit before the clock's Tick (at %d)", atClear, atTick)
	}
	if block := body(t, src, guard); !strings.Contains(block, clear) {
		t.Errorf("the out-of-match clear (at %d) must sit inside the %q block:\n%s", atClear, guard, block)
	}
	if n := exactLineCount(src, tick); n != 1 {
		t.Errorf("TickSelfCost calls the clock %d times (%q), want 1", n, tick)
	}
}
