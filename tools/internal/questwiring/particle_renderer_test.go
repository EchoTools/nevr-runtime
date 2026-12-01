package questwiring

import (
	"strings"
	"testing"
)

// #2188, #1631, #1642: the particle-renderer gate and the event-effect decision are the runtime's. The host tests (particle_renderer_test, particle_event_test,
// combat_install_test, quest_config_test) drive the behaviour; these pin what they cannot see: that the modules hook nothing and register no
// tick (so arena pays nothing at install or on a frame), where they sit in the table, that their keys are read, known, logged and documented, and
// that the plugin's twins are gone.

func TestTheParticleRendererModulesHookNothingAndRegisterNoTick(t *testing.T) {
	for _, f := range []string{"particle_renderer.cpp", "particle_renderer.h", "particle_event.cpp", "particle_event.h"} {
		code := stripComments(read(t, "src/quest/combat/"+f))
		for _, bad := range []string{"callback_thunk", "InstallThunk", "InstallAsmEntry", "GotHook", "GotDataSlot", "tick::Add", "combat_tick.h", "mprotect", "SwapWord"} {
			if strings.Contains(code, bad) {
				t.Errorf("%s names %s: the module is a decision and must install nothing", f, bad)
			}
		}
	}
	// Which levels the gate is shut on (the combat lobby and the lobbies arena players use included) is particle_renderer_test's, driven through a fake game.
	if strings.Contains(read(t, "src/quest/sentinel/hook_budget.h"), "particle_renderer") {
		t.Error("hook_budget.h has a row for a module that installs no hook")
	}
}

func TestTheParticleRendererRowsAreNormalOnlyAfterTheRefreshRateRowAndReadTheirOwnKeys(t *testing.T) {
	install := stripComments(read(t, "src/quest/combat/combat_install.cpp"))
	rr := strings.Index(install, `Module{"refresh_rate"`)
	p := strings.Index(install, `Module{"particle_renderer", nullptr, &ParticleRendererNormal}`)
	tev := strings.Index(install, `Module{"particle_event", nullptr, &ParticleEventNormal}`)
	if rr < 0 || p < rr || tev < p {
		t.Errorf("the rows are out of order or not normal-only: refresh_rate=%d particle_renderer=%d particle_event=%d", rr, p, tev)
	}
	for _, want := range []string{"particle_renderer::Install(g_config.particle_renderer.on)", "particle_event::Install(g_config.particle_event.on)"} {
		if !strings.Contains(install, want) {
			t.Errorf("combat_install.cpp does not call %s", want)
		}
	}
}

func TestEachParticleRendererKeyIsReadKnownLoggedAndDocumentedAndDefaultsOn(t *testing.T) {
	reader, schema := read(t, "src/quest/sentinel/quest_config.cpp"), read(t, "src/core/nevr_config.cpp")
	line, example := read(t, "src/quest/combat/combat_install.cpp"), read(t, "docs/reference/example-config.yaml")
	for _, key := range []string{"particle_renderer", "particle_event"} {
		for what, text := range map[string]string{"reader": reader, "schema": schema, "line": line} {
			if !strings.Contains(text, `"`+key+`"`) && !strings.Contains(text, `"combat.`+key+`"`) {
				t.Errorf("%s does not name %s", what, key)
			}
		}
		if !strings.Contains(example, "\n  # "+key+": ") {
			t.Errorf("the example config does not document %s", key)
		}
	}
	if !strings.Contains(reader, "ReadCombatSwitch(cfg, kCombatParticleRendererKey, r)") || !strings.Contains(reader, "ReadCombatSwitch(cfg, kCombatParticleEventKey, r)") {
		t.Error("a particle_renderer key is read with a fallback other than on")
	}
}

func TestEachParticleRendererModuleHasItsDoc(t *testing.T) {
	for _, n := range []string{"particle_renderer", "particle_event"} {
		if !exists(t, "docs/quest/combat/"+n+".md") {
			t.Errorf("docs/quest/combat/%s.md is missing", n)
		}
	}
}
