package combatwiring

import (
	"io/fs"
	"path/filepath"
	"strings"
	"testing"
)

// #2876 (B1): one owner of the game's EquipInit at 0xCF5E60 (ADR 0039). The port's binding (src/combat/equipment/equip_init.cpp,
// installed by src/runtime/combat/bindings/equip_init.cpp) is the one detour on that address, installed where the combat owner
// starts (combat.cpp's Install, before the combat net). The tac mod pick it observes lives in its own component
// (runtime/combat/tac_pick.cpp), with the LOADOUTS swap as an input. Each check names one way a second owner could be installed
// beside it.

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
		t.Errorf("veilnet.cpp calls equip_init::Install %d times, want 0: combat.cpp installs the binding before the combat net starts", n)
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

// The binding is installed before the combat net starts (the pick's slot filter rides it), and is taken back down when the slot
// filter is not installed: the observer and the filter are on together or not at all. A dispatch hook that failed leaves the
// filter in place, so the binding stays (the filter installs without the dispatch hooks; MatchControlStarted is the wrong test
// for this).
func TestTheBindingIsInstalledBeforeTheStartAndRemovedWhenItFails(t *testing.T) {
	t.Parallel()
	ordered(t, "combat Install", body(t, code(t, equipInitCombatCpp), "void Install(std::uintptr_t gameBase, bool isServer) {"),
		"equip_init_bind::Install(gameBase)",
		"veilnet::Start(isServer, match, at(Group::kMedigun).on)",
		"!tac_pick::SlotFilterInstalled() && equip_init_bind::Bound()",
		"equip_init_bind::Remove()")
	if !strings.Contains(code(t, tacPick), "bool SlotFilterInstalled() { return g_slots_hooked; }") {
		t.Errorf("tac_pick.cpp does not define SlotFilterInstalled as the slot filter's state: combat.cpp would take the binding back on the wrong state")
	}
	ordered(t, "InstallSlots", body(t, code(t, tacPick), "bool InstallSlots() {"),
		"for (int i = 0; i < static_cast<int>(refire::kSlotCount); ++i) {",
		"if (refire::OriginalSetter(i) == nullptr) {",
		"refire::SetSlotFilter(&SlotFilter)")
}

// combat.equip_init is the one variable between the stock run and the feature run (ADR 0052 open point 4): the binding is
// installed only when the pick's key and combat.veil are on, and the combat owner passes the key from its settings. The slot
// filter goes in only when the pick's binding is bound (the observer and the filter are on together or not at all).
func TestTheBindingIsInstalledOnlyWhenItsKeyIsOn(t *testing.T) {
	t.Parallel()
	src := code(t, equipInitCombatCpp)
	ordered(t, "combat Install", body(t, src, "void Install(std::uintptr_t gameBase, bool isServer) {"),
		"const bool pickWanted = TacPickWanted(s, cells);",
		"equip_init_bind::Install(gameBase)")
	ordered(t, "combat Install", body(t, src, "void Install(std::uintptr_t gameBase, bool isServer) {"),
		"const bool slotsWanted = veil && SlotFilterWanted(s, cells);",
		"const bool slotsReady = !at(Group::kEquipInit).on || equipReady;",
		"if (slotsWanted && slotsReady) tac_pick::InstallSlots();")
	if !strings.Contains(code(t, veilnet), "bool Start(bool is_server, bool match_control, bool medigun_server) {") {
		t.Errorf("veilnet::Start still takes the binding's readiness: the slot filter is the pick's now, and combat.cpp gates it")
	}
}

// LOADOUTS is match control, and the pick rides the same filter with match control off: the LOADOUTS input must be inert then,
// the setters EnforceLocal writes through are recorded only where match control runs, and a system that faulted is forgotten.
func TestLoadoutsIsInertWithoutMatchControl(t *testing.T) {
	t.Parallel()
	src := code(t, veilnet)
	loadout := body(t, src, "std::uint64_t LoadoutFilter(int slot, std::uint32_t handle, std::uint64_t item, bool local) {")
	if !strings.Contains(loadout, "if (!g_match_control) return 0;") {
		t.Errorf("veilnet.cpp's LoadoutFilter does not return 0 with match control off: the pick's filter would apply LOADOUTS's swaps")
	}
	install := body(t, src, "bool Install(bool server) {")
	ordered(t, "veilnet Install", install, "if (g_match_control) {", "RecordSlots();")
	if strings.Contains(install, "\n    RecordSlots();") {
		t.Errorf("veilnet.cpp records the setters outside the match-control block: ApplyClassic would run EnforceLocal with LOADOUTS off")
	}
	onlocal := body(t, src, "void OnLocalEquipInit(uint32_t idx, uint8_t *e) noexcept {")
	if !strings.Contains(onlocal, "if (!g_match_control) return;") {
		t.Errorf("veilnet.cpp's OnLocalEquipInit writes LOADOUTS's bookkeeping and line with match control off")
	}
	if !strings.Contains(src, "nevr_combat::tac_pick::ClearLocalEquipSystem();") {
		t.Errorf("veilnet.cpp's EnforceLocal does not forget a system that faulted: every later rule change reads it again")
	}
}

// veilnet never takes the binding down: its owner, combat.cpp, removes it when the combat net does not start.
func TestVeilnetNeverRemovesTheBinding(t *testing.T) {
	t.Parallel()
	if strings.Contains(code(t, veilnet), "equip_init::Remove(") {
		t.Errorf("veilnet.cpp calls equip_init::Remove: the binding is removed by its owner in combat.cpp (equip_init_bind::Remove)")
	}
}

// The binding goes in before the pick's Install sets the EC page, so the observer reads nothing until the page is set: a call in
// that window is not observed. The observer runs on the game's thread and Install on the boot thread, so the one publication is
// an atomic flag: the observer loads it with acquire before it reads g_base or g_page, and Install stores it with release after
// both are set.
func TestTheObserverWaitsForTheEdgeState(t *testing.T) {
	t.Parallel()
	src := code(t, tacPick)
	ordered(t, "EquipInitObserved", body(t, src, "void EquipInitObserved(const eq::equip_init::Fact& fact) noexcept {"),
		"if (!g_equip_page_ready.load(std::memory_order_acquire)) return;",
		"OnEquipInit(fact);")
	ordered(t, "Install", body(t, src, "bool Install(std::uintptr_t gameBase) {"),
		"g_base = ",
		"g_page = g_base + ecr::kPageRva;",
		"g_equip_page_ready.store(true, std::memory_order_release);")
	if !strings.Contains(src, "std::atomic<bool> g_equip_page_ready{false};") {
		t.Errorf("tac_pick.cpp does not declare g_equip_page_ready: the observer's publication of the EC page is gone")
	}
}

// The combat owner that starts the pick (its settings and its feature lines).
const equipInitCombatCpp = "src/runtime/combat/combat.cpp"

// The one file that installs the binding (the PC edge of the observer).
const equipInitBinding = "src/runtime/combat/bindings/equip_init.cpp"

// The pick's own component, off veilnet.cpp.
const tacPick = "src/runtime/combat/tac_pick.cpp"
