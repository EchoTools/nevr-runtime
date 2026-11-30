package combatwiring

import (
	"io/fs"
	"path/filepath"
	"strings"
	"testing"
)

// #2876 (B1): one owner of the game's EquipInit at 0xCF5E60 (ADR 0039). The port's binding (src/combat/equipment/equip_init.cpp,
// installed by src/runtime/combat/bindings/equip_init.cpp) is the one detour on that address, installed where the combat owner
// starts (combat.cpp's Install, before veilnet::Start). Each check names one way a second owner could be installed beside it.

// equipInitVeilnetNames are the identifiers only veilnet's detour of EquipInit uses. Any one of them in veilnet's code means the
// detour is still installed.
var equipInitVeilnetNames = []string{"g_real_equip_init", "EQUIP_INIT_RVA", "kEquipInitHead", "HookedEquipInit", "equipinit_fn"}

func TestEquipInitHasNoVeilnetDetour(t *testing.T) {
	t.Parallel()
	src := code(t, veilnet)
	for _, gone := range equipInitVeilnetNames {
		if strings.Contains(src, gone) {
			t.Errorf("veilnet.cpp still names %q: its detour on EquipInit (0xCF5E60) is a second owner of that address beside the port's binding (ADR 0039)", gone)
		}
	}
}

// The binding goes in once, in its own file; veilnet's code never installs it.
func TestEquipInitIsInstalledOnceByItsBinding(t *testing.T) {
	t.Parallel()
	if n := strings.Count(code(t, equipInitBinding), "equip_init::Install("); n != 1 {
		t.Errorf("%s calls equip_init::Install %d times, want 1 (equip_init_bind::Install, the one place the binding goes in)", equipInitBinding, n)
	}
	if n := strings.Count(code(t, veilnet), "equip_init::Install("); n != 0 {
		t.Errorf("veilnet.cpp calls equip_init::Install %d times, want 0: combat.cpp installs the binding before veilnet::Start", n)
	}
}

// The address and its pins belong to the port's files alone: no other PC runtime or combat source names them in code.
func TestEquipInitAddressHasNoOtherPCWriter(t *testing.T) {
	t.Parallel()
	pins := []string{"kEquipInitRva", "kEquipInitVa", "kEquipInitPrologue", "EQUIP_INIT_RVA", "0xcf5e60", "0x140cf5e60"}
	for _, dir := range []string{"src/runtime", "src/combat"} {
		err := filepath.WalkDir(filepath.Join(root(t), dir), func(path string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if d.IsDir() || !(strings.HasSuffix(path, ".cpp") || strings.HasSuffix(path, ".h")) {
				return nil
			}
			rel, err := filepath.Rel(root(t), path)
			if err != nil {
				return err
			}
			rel = filepath.ToSlash(rel)
			if strings.Contains(rel, "/tests/") || strings.Contains(rel, "_test.") || strings.HasPrefix(rel, "src/combat/equipment/") {
				return nil
			}
			src := strings.ToLower(code(t, rel))
			for _, pin := range pins {
				if strings.Contains(src, strings.ToLower(pin)) {
					t.Errorf("%s names %q in code: EquipInit's address has one owner, the port's binding in src/combat/equipment/ (ADR 0039)", rel, pin)
				}
			}
			return nil
		})
		if err != nil {
			t.Fatal(err)
		}
	}
}

// The binding is installed before the combat net starts (its slot filter rides it), and is taken back down when the slot filter
// is not installed: the observer and the filter are on together or not at all. A dispatch hook that failed leaves the filter
// in place, so the binding stays (the filter installs without the dispatch hooks; MatchControlStarted is the wrong test for this).
func TestTheBindingIsInstalledBeforeTheStartAndRemovedWhenItFails(t *testing.T) {
	t.Parallel()
	ordered(t, "combat Install", body(t, code(t, equipInitCombatCpp), "void Install(std::uintptr_t gameBase, bool isServer) {"),
		"equip_init_bind::Install(gameBase)",
		"veilnet::Start(isServer, match, at(Group::kMedigun).on, equipReady)",
		"!veilnet::SlotFilterInstalled() && equip_init_bind::Bound()",
		"equip_init_bind::Remove()")
	if !strings.Contains(code(t, veilnet), "bool SlotFilterInstalled() { return g_slots_hooked; }") {
		t.Errorf("veilnet.cpp does not define SlotFilterInstalled as the slot filter's state: combat.cpp would take the binding back on the wrong state")
	}
	ordered(t, "HookClassicSlots", body(t, code(t, veilnet), "bool HookClassicSlots() {"),
		"for (int i = 0; i < 3; ++i) {",
		"if (!g_equip_init_ready) {",
		"nevr_equipment_refire::SetSlotFilter(&FilterSlot)")
}

// combat.equip_init is the one variable between the stock run and the feature run (ADR 0052 open point 4): the binding is
// installed only when the match control is on and the key is on, and the combat owner passes the key from its settings.
func TestTheBindingIsInstalledOnlyWhenItsKeyIsOn(t *testing.T) {
	t.Parallel()
	src := code(t, equipInitCombatCpp)
	ordered(t, "combat Install", body(t, src, "void Install(std::uintptr_t gameBase, bool isServer) {"),
		"const bool equipWanted = at(Group::kEquipInit).on && match;",
		"equip_init_bind::Install(gameBase)")
	if !strings.Contains(body(t, code(t, veilnet), "bool Start(bool is_server, bool match_control, bool medigun_server, bool equip_init_ready) {"),
		"g_equip_init_ready = equip_init_ready;") {
		t.Errorf("veilnet::Start does not record that the binding is ready: a refused binding would not refuse the slot filter")
	}
}

// veilnet never takes the binding down: its owner, combat.cpp, removes it when the combat net does not start.
func TestVeilnetNeverRemovesTheBinding(t *testing.T) {
	t.Parallel()
	if strings.Contains(code(t, veilnet), "equip_init::Remove(") {
		t.Errorf("veilnet.cpp calls equip_init::Remove: the binding is removed by its owner in combat.cpp (equip_init_bind::Remove)")
	}
}

// The binding goes in before veilnet's Install sets the EC page, so the observer reads nothing until the page is set: a call in
// that window is not observed (before the move, the detour did not exist in that window). The observer runs on the game's thread
// and Install on the boot thread, so the one publication is an atomic flag: the observer loads it with acquire before it reads
// g_base or g_page, and Install stores it with release after both are set.
func TestTheObserverWaitsForTheEdgeState(t *testing.T) {
	t.Parallel()
	src := code(t, veilnet)
	ordered(t, "EquipInitObserved", body(t, src, "void EquipInitObserved(const nevr_combat_equipment::equip_init::Fact &fact) noexcept {"),
		"if (!g_equip_page_ready.load(std::memory_order_acquire)) return;",
		"OnEquipInit(fact);")
	ordered(t, "Install", body(t, src, "bool Install(bool server) {"),
		"g_base = ",
		"g_page = g_base + ecr::kPageRva;",
		"g_equip_page_ready.store(true, std::memory_order_release);")
	if n := strings.Count(src, "g_equip_page_ready"); n != 3 {
		t.Errorf("veilnet.cpp names g_equip_page_ready %d times, want 3 (its declaration, Install's store, the observer's load)", n)
	}
}

// The combat owner that starts veilnet (its settings and its feature lines).
const equipInitCombatCpp = "src/runtime/combat/combat.cpp"

// The one file that installs the binding (the PC edge of the observer).
const equipInitBinding = "src/runtime/combat/bindings/equip_init.cpp"
