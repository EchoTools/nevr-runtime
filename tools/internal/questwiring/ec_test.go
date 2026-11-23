package questwiring

import (
	"regexp"
	"strings"
	"testing"
)

// #2187: the EC client and NEUTRON effects are the runtime's source files. The host tests (ec_test, ec_page_test, ecfx_test) drive the
// behaviour; these pin what they cannot see: that ec_targets.h pins every slot ec hooks, and that ec hooks only through thunks. The combat
// install table installs neither module (removed_cat_modules_test.go pins that, their keys and the example config), so these pin the module files only.

// Every slot ec_targets.h pins.
var ecSlots = []string{"0x36d3e88", "0x36db3d0", "0x36cb1b0", "0x36ea1b0", "0x36f1878", "0x6e1238", "0x731ee8", "0x37af5f8"}

func TestEcTargetsPinsEveryEcSlot(t *testing.T) {
	targets := read(t, "src/quest/combat/ec_targets.h")
	for _, slot := range ecSlots {
		if !strings.Contains(strings.ToLower(targets), slot) {
			t.Errorf("ec_targets.h must pin %s", slot)
		}
	}
}

func TestEcHooksOnlyThroughThunksAndTheManager(t *testing.T) {
	code := stripComments(read(t, "src/quest/combat/ec.cpp") + read(t, "src/quest/combat/ecfx.cpp"))
	for _, forbidden := range []string{"SwapWord", "InstallImportHook", "InstallAsmEntry", "mprotect", "PROT_WRITE", "thread_local"} {
		if strings.Contains(code, forbidden) {
			t.Errorf("ec / ecfx must install only through InstallThunk; they name %s", forbidden)
		}
	}
	if n := len(regexp.MustCompile(`NEVR_HOOK_RECORD\(`).FindAllString(code, -1)); n != 8 {
		t.Errorf("want eight hook records (recvfrom, sendto, three WriteLogV, Reload, Unload, LobbySettingsCB #2333), got %d", n)
	}
}
