package combatwiring

import (
	"strings"
	"testing"
)

// exactLineCount counts the lines of src that are, once trimmed, exactly want.
func exactLineCount(src, want string) int {
	n := 0
	for _, line := range strings.Split(src, "\n") {
		if strings.TrimSpace(line) == want {
			n++
		}
	}
	return n
}

// #2805: the DOT trigger fix's Register and the translocator fix's Register are documented as called from combat.cpp, and nothing
// called them. Each is called once, behind its gate: the DOT trigger fix gates on the script hook table, not a combat group, so it
// is ungated beside the DOT FIELD fix; the translocator fix (its PC binding, src/runtime/combat/bindings/loc_script.cpp, #2242
// H-LOC) takes the token the item-use relay adds, in cells the cells gate checked, so it is called where the relay is armed
// (itemUse, combat.veil and the cells gate; D16), not where VeilNet started. The DOT FIELD fix and the DOT trigger fix are
// registered only through their PC bindings (src/runtime/combat/bindings/dot_script.cpp and dot_trigger.cpp, #2850), which
// replaced the stock files' Registers. The lines are compared whole, so a gate added or removed on either call fails, and the
// translocator fix is registered only through its binding.
func TestTheDotTriggerAndLocFixRegisterBehindTheirGates(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	const dotScript = "::nevr_combat::binding_dot_script::Register();"
	if n := exactLineCount(src, dotScript); n != 1 {
		t.Errorf("combat.cpp has the ungated line %q %d times, want 1", dotScript, n)
	}
	if n := exactLineCount(src, "dot_script::Register();"); n != 0 {
		t.Errorf("combat.cpp calls the deleted stock dot_script::Register(); (%d lines); the DOT FIELD fix is registered through ::nevr_combat::binding_dot_script::Register()", n)
	}
	const dotTrigger = "::nevr_combat::binding_dot_trigger::Register();"
	if n := exactLineCount(src, dotTrigger); n != 1 {
		t.Errorf("combat.cpp has the ungated line %q %d times, want 1", dotTrigger, n)
	}
	if n := exactLineCount(src, "dot_trigger::Register();"); n != 0 {
		t.Errorf("combat.cpp calls the deleted stock dot_trigger::Register(); (%d lines); the DOT trigger fix is registered through ::nevr_combat::binding_dot_trigger::Register()", n)
	}
	const gated = "if (itemUse) loc_script_binding::Register();"
	if n := exactLineCount(src, gated); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", gated, n)
	}
	if n := exactLineCount(src, "loc_script_binding::Register();"); n != 0 {
		t.Errorf("combat.cpp calls loc_script_binding::Register(); ungated (%d lines), want it only where the item-use relay is armed", n)
	}
	// The gate is the relay's arming, computed before the registration from combat.veil and the cells gate (veilWanted), not from
	// VeilNet's start.
	ordered(t, "combat.cpp", src, "const bool itemUse = item_use_cutover::Start(veilWanted, isServer);", gated)
	if n := strings.Count(src, "loc_script::Register("); n != 0 {
		t.Errorf("combat.cpp calls loc_script::Register (%d times); the translocator fix is registered through loc_script_binding::Register", n)
	}
}

// #2242 H-LOC: the teleport's effect is the stun burst and then the teleport's sound, the order his fix_loc_fx.py stubs run in. The
// sound is the shared detonator surface's PlaySoundEffect with the rules' LOC event, called from the one function both hooks run
// their effect through, so neither hook can gain or lose the sound alone. The surface names it and the drone binding defines it;
// a copy of the sound-node body in the translocator's binding would be a second implementation of the detonator's sound.
func TestTheLocEffectIsTheBurstThenTheDetonatorSound(t *testing.T) {
	t.Parallel()
	const binding = "src/runtime/combat/bindings/loc_script.cpp"
	src := code(t, binding)
	ordered(t, "RunLocEffect", body(t, src, "void RunLocEffect(void* ctx) {"),
		"::nevr_combat::binding_drone_script::SpawnEffect(ctx, LocSpawnSpec());",
		"::nevr_combat::binding_drone_script::PlaySoundEffect(ctx, rules::kLocSoundEvent);")
	runs := strings.Count(src, "RunLocEffect(")
	if runs != 3 { // the definition and the two hooks
		t.Errorf("%s runs RunLocEffect %d times, want the definition and both hooks (3)", binding, runs)
	}
	if n := strings.Count(src, "::nevr_combat::binding_drone_script::PlaySoundEffect("); n != 1 {
		t.Errorf("%s calls PlaySoundEffect %d times, want once, in RunLocEffect", binding, n)
	}
	const surface = "src/runtime/combat/bindings/drone_script_surface.h"
	if !strings.Contains(code(t, surface), "void PlaySoundEffect(void* ctx, std::uint32_t event);") {
		t.Errorf("%s no longer declares PlaySoundEffect", surface)
	}
	const drone = "src/runtime/combat/bindings/drone_script.cpp"
	if !strings.Contains(code(t, drone), "void PlaySoundEffect(void* ctx, std::uint32_t event) {") {
		t.Errorf("%s no longer defines PlaySoundEffect", drone)
	}
}
