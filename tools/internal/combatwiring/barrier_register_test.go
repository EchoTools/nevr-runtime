package combatwiring

import (
	"strings"
	"testing"
)

// #2242 (H-BARR): barrier_copies::Register() adds the UMBRAL VEIL and NEUTRON copies' six value rows to the script hook table.
// Its header says combat.cpp calls it once, in the veil group, and nothing did, so the rows were never registered. It is
// called under veil, as the translocator fix is: the copies are the barrier copies VeilNet's tac mod uses, and VeilNet runs only
// where veil is on. The line is compared whole, so a gate added or removed fails.
func TestTheBarrierCopiesFixRegistersUnderVeil(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	if n := exactLineCount(src, "if (veil) barrier_copies::Register();"); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", "if (veil) barrier_copies::Register();", n)
	}
	if n := exactLineCount(src, "barrier_copies::Register();"); n != 0 {
		t.Errorf("combat.cpp calls barrier_copies::Register(); ungated (%d lines), want it only under veil", n)
	}
}

// The veil and point uses come from the game's cooldown node (src/runtime/combat/combat.cpp NoticeLocalUse, ADR 0039), so the barrier
// copies write no use counter: no send row, no counter pointer, no EC page cell in the copies' module (the item-use relay reads only the
// teleport counter, whose writer is loc_script's). This pins that the copies' Register adds the six value rows and nothing else.
func TestTheBarrierCopiesWriteNoUseCounter(t *testing.T) {
	t.Parallel()
	for _, path := range []string{
		"src/runtime/combat/barrier_copies.h",
		"src/runtime/combat/barrier_copies.cpp",
		"src/runtime/combat/bindings/barrier_copies.cpp",
		"src/combat/barrier/barrier_copies_rules.h",
		"src/combat/barrier/barrier_copies_targets.h",
	} {
		src := code(t, path)
		for _, gone := range []string{"UseRva", "kSendRva", "kSendBytes", "CountedSend", "UseHook", "kHookCount", "kHookRules", "use_counter"} {
			if strings.Contains(src, gone) {
				t.Errorf("%s names %q: a barrier copy writes no use counter, the veil and point use is the cooldown node's", path, gone)
			}
		}
	}
	src := code(t, "src/runtime/combat/barrier_copies.cpp")
	fn := body(t, src, "void Register() {")
	if n := strings.Count(fn, "nevr_script_hooks::Register(rows, kRowCount);"); n != 1 {
		t.Errorf("Register adds the value rows %d times, want 1:\n%s", n, fn)
	}
	if n := strings.Count(fn, "nevr_script_hooks::Register("); n != 1 {
		t.Errorf("Register calls the script hook table %d times, want 1 (the six value rows):\n%s", n, fn)
	}
}
