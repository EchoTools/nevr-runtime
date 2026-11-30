package combatwiring

import (
	"strings"
	"testing"
)

// nevr-cat-removal step 4: the pick's functions moved to tac_pick.cpp (its one owner, ADR 0039), and veilnet.cpp must not take
// them back. A second definition in veilnet.cpp would be a second owner of the pick, which is the cutover's whole point.
func TestTheTacPickStaysOffVeilnet(t *testing.T) {
	t.Parallel()
	src := code(t, veilnet)
	for _, gone := range []string{"PickTacMod", "OnEquipInit", "FilterSlot", "HookClassicSlots"} {
		if strings.Contains(src, gone) {
			t.Errorf("veilnet.cpp names %s: the tac pick's owner is tac_pick.cpp (ADR 0039)", gone)
		}
	}
}

// #2242 (EchoCombat 2.0.8): the tac mod pick also comes from the local player's tac mod slot(the slot setter's filter), because
// nEVR sends the profile itself and the platform module's profile log line is not written under it. This pins that the pick's
// SlotFilter takes the local slot's pick through PickTacMod (which asks the gate header and writes the selection the guard reads),
// with the LOADOUTS swap as an input (ADR 0039 decision 2).
func TestTacPickTakesTheTacModPickFromTheLocalSlot(t *testing.T) {
	src := code(t, tacPick)
	filter := body(t, src, "std::uint64_t SlotFilter(int slot, void* component, std::uint32_t handle, std::uint64_t item) {")
	for _, want := range []string{
		"rules::ReadSetterCall(",
		"veilnet::LoadoutFilter(slot, handle, item, v.local)",
		"g_equip_page_ready.load(std::memory_order_acquire) && v.pick.has_value()) PickTacMod(*v.pick)",
	} {
		if !strings.Contains(filter, want) {
			t.Errorf("SlotFilter does not %s", want)
		}
	}
	pick := body(t, src, "void PickTacMod(std::uint64_t sym) {")
	for _, want := range []string{
		"gate::PickFromSlot(sym, ecr::Load64(g_page + ecr::kEquipSel))",
		"ecr::StoreSelected(g_page, sym);",
		"InterlockedExchange64(&g_selected_pending, static_cast<LONG64>(sym))",
	} {
		if !strings.Contains(pick, want) {
			t.Errorf("PickTacMod does not %s", want)
		}
	}
}
