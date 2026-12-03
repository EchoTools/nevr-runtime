package combatwiring

import (
	"strings"
	"testing"
)

// The damageable enable pass-through (runtime/combat/bindings/damageable_enable_pass_entry.h): combat.cpp's Start installs it on a server in a
// scenario build only (#ifdef NEVR_SCENARIO_CONTROL, as its one reader there, damage_op.cpp, is compiled), inside the block that installs the
// apply pass-through, so a release server gets no hook; StartLocalUse installs it on a client in every build, with the shooter lookup's edges,
// because the client's POWER BOOST use names the local player's damageable through the game's lookup on this system (issue #2966); and the
// scenario damage op takes its system through ChooseSystem with the enabled system first and the apply path's second. A deleted install, an
// ungated server one, one moved out of the server block, a client without it, or an op that reads only the apply path's system fails.
func TestTheDamageableEnablePassThroughIsInstalledOnAClientAndOnAScenarioServer(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	const install = "nevr_combat::binding_damageable_enable::InstallDamageableEnable(imageBase);"
	if n := exactLineCount(src, install); n != 2 {
		t.Fatalf("combat.cpp has the line %q %d times, want 2 (the scenario server's and the client's)", install, n)
	}
	local := body(t, src, "void StartLocalUse(bool isServer, std::uintptr_t imageBase) {")
	if !strings.Contains(trimLines(local), install) || !strings.Contains(trimLines(local), "nevr_combat::binding_process_damage_pass::InstallShooterLookup(imageBase);") {
		t.Errorf("StartLocalUse must install the shooter lookup and the damageable enable record for a client, in every build:\n%s", local)
	}
	ret, at := strings.Index(trimLines(local), "if (isServer) return;"), strings.Index(trimLines(local), install)
	if ret < 0 || ret > at {
		t.Errorf("StartLocalUse must return on a server before it installs the enable record (return at %d, install at %d)", ret, at)
	}
	start := body(t, src, "bool Start(bool isServer, std::uintptr_t imageBase) {")
	block := body(t, start, "if (isServer) {")
	const gated = "#ifdef NEVR_SCENARIO_CONTROL\n" + install + "\n#endif"
	if !strings.Contains(trimLines(block), gated) {
		t.Errorf("the enable install must sit inside Start's %q block, alone between #ifdef NEVR_SCENARIO_CONTROL and #endif (its one reader, the scenario damage op, exists only in a scenario build):\n%s", "if (isServer) {", block)
	}
}

// trimLines trims each line and drops the empty ones, so a block's lines compare without their indentation.
func trimLines(src string) string {
	var out []string
	for _, line := range strings.Split(src, "\n") {
		if l := strings.TrimSpace(line); l != "" {
			out = append(out, l)
		}
	}
	return strings.Join(out, "\n")
}

func TestTheDamageOpPrefersTheEnabledSystem(t *testing.T) {
	t.Parallel()
	src := strings.Join(strings.Fields(code(t, "src/runtime/scenario/damage_op.cpp")), " ")
	const read = "void* const system = ChooseSystem(nevr_combat::binding_damageable_enable::g_enabled_system.load(std::memory_order_acquire), " +
		"apply_pass::g_last_system.load(std::memory_order_acquire));"
	if n := strings.Count(src, read); n != 1 {
		t.Errorf("damage_op.cpp reads its system as %q %d times, want 1", read, n)
	}
}

// The install (damageable_enable_pass_install.cpp) is the Windows edge no unit test builds. It is compiled in every build (a client installs it
// in a release DLL); its call sites decide who runs it. Each pass-through's resolve, prologue check and attach name its own pin
// and entry, through the shared install order; the disable is attached first and a refused disable returns before the enable, so a system
// is never recorded without the hook that forgets it; and the new-system line is hooked up. A gate that hides it from a release client, a resolve or check of another
// pin, an attach of another entry, an enable before the disable, or a dropped line fails.
func TestTheDamageableEnableInstallNamesItsOwnPinsAndEntriesInOrder(t *testing.T) {
	t.Parallel()
	raw := trimLines(code(t, "src/runtime/combat/bindings/damageable_enable_pass_install.cpp"))
	if strings.Contains(raw, "NEVR_SCENARIO_CONTROL") {
		t.Errorf("damageable_enable_pass_install.cpp must not be gated by NEVR_SCENARIO_CONTROL: a client installs it in a release build")
	}
	src := strings.Join(strings.Fields(raw), " ")
	ordered := []string{
		"nevr_combat::binding_pass_through::InstallPassThroughSlot( g_stock_disable,",
		"nevr::ResolveVA_Checked(imageBase, pins::kDamageableDisable)",
		"nevr::ValidatePrologue(at, pins::kDamageableDisablePrologue.data(), pins::kPrologueBytes)",
		"PatchDetour(slot, reinterpret_cast<PVOID>(&DamageableDisablePassThroughEntry), name) != FALSE",
		"if (!disable) return false;",
		"g_on_new_system = &SayNewSystem;",
		"nevr_combat::binding_pass_through::InstallPassThroughSlot( g_stock_enable,",
		"nevr::ResolveVA_Checked(imageBase, pins::kDamageableEnable)",
		"nevr::ValidatePrologue(at, pins::kDamageableEnablePrologue.data(), pins::kPrologueBytes)",
		"PatchDetour(slot, reinterpret_cast<PVOID>(&DamageableEnablePassThroughEntry), name) != FALSE",
	}
	last := -1
	for _, want := range ordered {
		if n := strings.Count(src, want); n != 1 {
			t.Errorf("damageable_enable_pass_install.cpp has %q %d times, want 1", want, n)
			continue
		}
		at := strings.Index(src, want)
		if at < last {
			t.Errorf("damageable_enable_pass_install.cpp has %q out of order (the disable is installed and checked before the enable)", want)
		}
		last = at
	}
}
