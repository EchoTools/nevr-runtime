package questwiring

import (
	"strings"
	"testing"
)

// The Quest combat install table installs none of Cat's six EchoCombat modules (ec, ecfx, powerboost, dronekill, dronemuzzle,
// droneguard): no combat.* key can turn them on, and since the owner's amendment of 2026-12-01 their keys are not settings at
// all — no field, no reader, no schema entry, no example line. Their sources and their own host tests stay in the tree until
// the module files are rewritten or deleted. These tests pin that state from the sources, which the host tests of the table
// (combat_install_test) cannot see: a row, an install call or an include put back, and a key put back.

// removedCatModules are the six modules the table does not install.
var removedCatModules = []string{"ec", "ecfx", "powerboost", "dronekill", "dronemuzzle", "droneguard"}

// removedCatKeys are the combat.* keys of the six that the owner's amendment removed, with the CombatConfig field each had.
var removedCatKeys = []struct{ key, field, constant string }{
	{"ec", "CombatSwitch ec;", "kCombatEcKey"},
	{"ec_words", "CombatText ecWords;", "kCombatEcWordsKey"},
	{"ecfx", "CombatSwitch ecfx;", "kCombatEcfxKey"},
	{"powerboost_stage", "CombatInt powerboostStage{", "kCombatPowerboostStageKey"},
	{"dronekill", "CombatSwitch dronekill{", "kCombatDronekillKey"},
	{"dronemuzzle", "CombatSwitch dronemuzzle{", "kCombatDronemuzzleKey"},
	{"droneguard", "CombatSwitch droneguard;", "kCombatDroneguardKey"},
}

func TestTheCatModulesHaveNoTableRowNoInstallCallAndNoInclude(t *testing.T) {
	table := stripComments(read(t, "src/quest/combat/combat_install.cpp"))
	for _, name := range removedCatModules {
		if strings.Contains(table, `Module{"`+name+`"`) {
			t.Errorf("combat_install.cpp has a kModules row for %s: the table does not install it", name)
		}
		if strings.Contains(table, name+"::Install(") {
			t.Errorf("combat_install.cpp calls %s::Install(: the table does not install it", name)
		}
		if strings.Contains(table, `#include "quest/combat/`+name+`.h"`) {
			t.Errorf("combat_install.cpp includes %s.h: nothing in the table uses it", name)
		}
	}
	// Nothing to report any more: the record that named the removed modules' keys went with the keys.
	if strings.Contains(table, "combat_install_removed") {
		t.Error("combat_install.cpp still writes the combat_install_removed record, whose keys no longer exist")
	}
}

func TestTheCatModulesAreNoReaderOfTheScopeRow(t *testing.T) {
	scopeRow := body(t, stripComments(read(t, "src/quest/combat/combat_install.cpp")), "ModuleResult ScopeNormal()")
	for _, term := range []string{"g_config.ec.", "g_config.ecfx.", "g_config.dronekill.", "g_config.dronemuzzle.", "g_config.droneguard.",
		"g_config.powerboostStage", "powerboost::"} {
		if strings.Contains(scopeRow, term) {
			t.Errorf("ScopeNormal() reads %s: a module the table does not install must not keep the scope's refresh registered", term)
		}
	}
}

func TestTheCatModulesHaveNoKeys(t *testing.T) {
	header, reader, schema := read(t, "src/quest/sentinel/quest_config.h"), read(t, "src/quest/sentinel/quest_config.cpp"), read(t, "src/core/nevr_config.cpp")
	example := read(t, "docs/reference/example-config.yaml")
	for _, k := range removedCatKeys {
		for what, text := range map[string]string{"quest_config.cpp": reader, "nevr_config.cpp": schema, "the example config": example} {
			if strings.Contains(text, `"combat.`+k.key+`"`) || strings.Contains(text, "`combat."+k.key+"`") {
				t.Errorf("%s still names combat.%s: the key was removed, not renamed (owner, 2026-12-01)", what, k.key)
			}
		}
		if strings.Contains(header, k.field) {
			t.Errorf("CombatConfig still has the field %q for combat.%s", k.field, k.key)
		}
		if strings.Contains(reader, k.constant) {
			t.Errorf("quest_config.cpp still has %s, the reader for combat.%s", k.constant, k.key)
		}
	}
}
