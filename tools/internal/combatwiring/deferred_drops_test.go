package combatwiring

import "testing"

// The heals the heal bubble body queues on the game space's deferred method queue (the body's install debt, ADR 0051 rule 5): the queue path
// goes through the binding's stand-in, which drops the heal and counts it, and combat.cpp's overcharge_cutover::OnFrame takes the count and
// writes the rise line at Warning. That line is the live sighting that decides the debt's end condition, so the take, the guard and the text
// are pinned whole and ordered inside OnFrame: a deleted take, an inverted guard, a demoted level or a changed text fails.
func TestTheDeferredDropCountIsTakenAndWarnedInOnFrame(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	const take = "const std::uint64_t queuedDrops = nevr_combat::binding_update_active_heal_bubble::TakeDeferredDrops();"
	const guard = "if (queuedDrops != 0) {"
	const text = `"[NEVR.COMBAT] heal queued off the main thread dropped count=%llu (the body reached the game's deferred-queue path, whose PC layout "`
	for _, line := range []string{take, guard, text} {
		if n := exactLineCount(src, line); n != 1 {
			t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
		}
	}
	ordered(t, "overcharge_cutover::OnFrame", body(t, src, "void OnFrame() {"),
		take,
		guard,
		"EchoVR::LogLevel::Warning,",
		text,
		"static_cast<unsigned long long>(queuedDrops));")
}

// The install's outcome reaches both of Start's lines: the cone is installed whenever the OVERCHARGE group starts, on either role, so its
// OnOff flag is on the installed line and the not-started line alike. A dropped argument, a swapped flag or a removed field fails.
func TestTheConeInstallOutcomeReachesBothOfStartsLines(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	for _, line := range []string{
		"const bool cone = nevr_combat::binding_update_active_heal_bubble_install::InstallUpdateActiveHealBubble(imageBase);",
		"\"[NEVR.COMBAT] overcharge hooks installed server=%s heal=%s damage=%s apply=%s shooter_lookup=%s cone=%s activation=%s (heal is the damageable subsystem's entry; damage and apply run the stock function with OVERCHARGE's input; activation is the game's heal-bubble activation, this client's own use)\",",
		"OnOff(isServer), OnOff(heal), OnOff(damage), isServer ? OnOff(apply) : \"server_only\", isServer ? OnOff(shooterLookup) : \"server_only\",",
		"OnOff(cone), isServer ? \"client_only\" : OnOff(activation));",
		"\"[NEVR.COMBAT] overcharge not started server=%s heal=%s damage=%s cone=%s (the OVERCHARGE rules are not wired; ordinary damage runs the \"",
		"OnOff(isServer), OnOff(heal), OnOff(damage), OnOff(cone),",
	} {
		if n := exactLineCount(src, line); n != 1 {
			t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
		}
	}
	ordered(t, "combat::Start", body(t, src, "bool Start(bool isServer, std::uintptr_t imageBase) {"),
		"nevr_combat::binding_heal_server_install::InstallHealServer(imageBase);",
		"const bool cone = nevr_combat::binding_update_active_heal_bubble_install::InstallUpdateActiveHealBubble(imageBase);",
		"g_wanted = heal && damage;")
}
