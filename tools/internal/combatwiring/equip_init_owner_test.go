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

// The binding goes in once, in its own file; veilnet's code never installs it.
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
