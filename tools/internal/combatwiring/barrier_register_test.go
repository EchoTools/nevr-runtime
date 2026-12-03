package combatwiring

import (
	"strings"
	"testing"
)

// #2242 (H-BARR): the barrier copies' binding (src/runtime/combat/bindings/barrier_copies.cpp) adds the UMBRAL VEIL and NEUTRON
// copies' priming-node rows to the script hook table. It is called once, under veil, as the translocator fix is: the copies are
// the barrier copies the veil group's tac mods use. The line is compared whole, so a gate added or removed fails.
func TestTheBarrierCopiesFixRegistersUnderVeil(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	const line = "if (veil) nevr_combat::binding_barrier_copies::Register();"
	if n := exactLineCount(src, line); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
	}
	if n := exactLineCount(src, "nevr_combat::binding_barrier_copies::Register();"); n != 0 {
		t.Errorf("combat.cpp calls the barrier copies' Register ungated (%d lines), want it only under veil", n)
	}
	if strings.Contains(src, "runtime/combat/barrier_copies.h") {
		t.Errorf("combat.cpp includes runtime/combat/barrier_copies.h, the removed byte-patch module")
	}
}

// The copies' only change is the priming hologram, made by replacing the two ShowModel nodes through detour rows: no byte patch
// row (the wall marker is gone: nothing reads it), no use counter (the veil and point use is the cooldown node's).
func TestTheBarrierCopiesAreHookRowsOnly(t *testing.T) {
	t.Parallel()
	for _, path := range []string{
		"src/runtime/combat/bindings/barrier_copies.cpp",
		"src/combat/barrier/barrier_copies_rules.h",
		"src/combat/barrier/barrier_copies_targets.h",
	} {
		src := code(t, path)
		for _, gone := range []string{"UseRva", "kSendRva", "CountedSend", "use_counter", "nevr_script_hooks::Patch", "kSmokeMarker", "kPointMarker", "ParamSymbol"} {
			if strings.Contains(src, gone) {
				t.Errorf("%s names %q: the barrier copies install only their priming-node detour rows", path, gone)
			}
		}
	}
	src := code(t, "src/runtime/combat/bindings/barrier_copies.cpp")
	fn := body(t, src, "void Register() {")
	if n := strings.Count(fn, "nevr_script_hooks::Register(rows, kRowCount);"); n != 1 {
		t.Errorf("Register adds the node rows %d times, want 1:\n%s", n, fn)
	}
	if n := strings.Count(fn, "nevr_script_hooks::Register("); n != 1 {
		t.Errorf("Register calls the script hook table %d times, want 1 (the four node rows):\n%s", n, fn)
	}
}
