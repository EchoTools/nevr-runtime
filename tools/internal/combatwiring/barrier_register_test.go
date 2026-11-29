package combatwiring

import "testing"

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
