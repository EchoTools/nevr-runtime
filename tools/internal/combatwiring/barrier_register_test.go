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

// #2870 (brief 19 B3): the item-use relay reads four use counters and adds the four token blocks, so each cell has one writer. The
// token blocks' one adder is the relay (#2838: ec_test.go pins that veilnet has no AddToken, and its client branch drops a carried
// type), and the veil and point use counters are the barrier copies' two sends, one per copy. This pins the installed set: two send
// rows, each counted in its own cell. It does not prove the detour's increment (that is the binding's test, which needs windows.h)
// and it does not cover the teleport counter (loc_script's) or the overcharge counter, which the relay reads but nothing writes.
func TestTheBarrierCopiesCountEachCopysUseInItsOwnCell(t *testing.T) {
	t.Parallel()
	hdr := code(t, "src/runtime/combat/barrier_copies.h")
	for _, want := range []string{
		"inline constexpr std::size_t kHookCount = 2;",
		"inline constexpr std::uint32_t kPointUseRva = nevr_ec::kPageRva + nevr_ec::kPointUse;",
		"inline constexpr std::uint32_t kVeilUseRva = nevr_ec::kPageRva + nevr_ec::kVeilUse;",
	} {
		if n := exactLineCount(hdr, want); n != 1 {
			t.Errorf("barrier_copies.h has %q %d times, want 1", want, n)
		}
	}

	src := code(t, "src/runtime/combat/barrier_copies.cpp")
	fn := body(t, src, "void Register() {")
	for _, want := range []string{
		"g_use_counter = reinterpret_cast<volatile std::int32_t*>(page + kVeilUseRva);",
		"g_point_use_counter = reinterpret_cast<volatile std::int32_t*>(page + kPointUseRva);",
		"{kSmokeScript, kSendRva, kSendBytes, sizeof kSendBytes, reinterpret_cast<void*>(&UseHook),",
		"{kPointScript, kSendRva, kSendBytes, sizeof kSendBytes, reinterpret_cast<void*>(&PointUseHook),",
	} {
		if n := strings.Count(fn, want); n != 1 {
			t.Errorf("barrier_copies.cpp's Register has %q %d times, want 1:\n%s", want, n, fn)
		}
	}
	if n := strings.Count(fn, "nevr_script_hooks::Register(hooks, kHookCount);"); n != 1 {
		t.Errorf("Register adds the send rows %d times, want 1", n)
	}
	// Two send rows, and no third: the stock barrier's send is never counted (its cell is the game's own).
	if n := strings.Count(fn, "kSendRva, kSendBytes, sizeof kSendBytes,"); n != 2 {
		t.Errorf("Register has %d send rows, want 2 (one per copy):\n%s", n, fn)
	}
}
