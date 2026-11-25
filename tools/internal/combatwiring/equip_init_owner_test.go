package combatwiring

import (
	"io/fs"
	"path/filepath"
	"strings"
	"testing"
)

// #2876 (B1): one owner of the game's EquipInit at 0xCF5E60 (ADR 0039). The port's binding (src/combat/equipment/equip_init.cpp)
// is the one detour on that address, installed where the combat owner starts (veilnet.cpp's HookClassicSlots). Each check names
// one way a second owner could be installed beside it; each fails while veilnet's own detour is still in place.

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

func TestEquipInitIsInstalledOnceFromVeilnetsStart(t *testing.T) {
	t.Parallel()
	if n := strings.Count(code(t, veilnet), "equip_init::Install("); n != 1 {
		t.Errorf("veilnet.cpp calls equip_init::Install %d times, want 1 (HookClassicSlots, where the combat owner starts)", n)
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

// The binding is installed before the slot filter that rides it, and the filter's failure takes the binding back down: the
// observer and the filter are on together or not at all.
func TestTheBindingIsInstalledBeforeTheFilterAndRemovedWithIt(t *testing.T) {
	t.Parallel()
	ordered(t, "HookClassicSlots", body(t, code(t, veilnet), "bool HookClassicSlots() {"),
		"for (int i = 0; i < 3; ++i) {",
		"nevr_combat_equipment::equip_init::Install(reinterpret_cast<std::uintptr_t>(g_base), &OnEquipInit)",
		"nevr_equipment_refire::SetSlotFilter(&FilterSlot)",
		"nevr_combat_equipment::equip_init::Remove();")
}

// Teardown takes the filter off, commits the veilnet transaction, and only then removes the binding.
func TestUninstallRemovesTheBindingAfterTheTransactionCommits(t *testing.T) {
	t.Parallel()
	ordered(t, "Uninstall", body(t, code(t, veilnet), "void Uninstall() {"),
		"nevr_equipment_refire::SetSlotFilter(nullptr);",
		"DetourTransactionCommit();",
		"\n    nevr_combat_equipment::equip_init::Remove();")
}
