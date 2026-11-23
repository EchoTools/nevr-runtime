package questwiring

import (
	"strings"
	"testing"
)

// The Quest combat install table installs none of Cat's six EchoCombat modules (ec, ecfx, powerboost, dronekill, dronemuzzle, droneguard):
// no combat.* key can turn them on. Their sources and their own host tests stay in the tree until the module files are deleted, and their
// keys are still parsed and logged, with no effect. These tests pin that state from the sources, which the host tests of the table
// (combat_install_test: TheRemovedModulesAreNotInstalledWhateverTheirKeysSay) cannot see: a row, an install call, an include or a scope term
// put back, a key dropped from the reader, and the example config's statement that the keys are not installed.

// removedCatModules are the six modules the table does not install.
var removedCatModules = []string{"ec", "ecfx", "powerboost", "dronekill", "dronemuzzle", "droneguard"}

// removedCatKeys are every combat.* key of the six, with the CombatConfig field and the reader line that parses it.
var removedCatKeys = []struct{ key, field, reader string }{
	{"ec", "CombatSwitch ec;", "r.config.combat.ec = ReadCombatSwitch(cfg, kCombatEcKey, r);"},
	{"ec_words", "CombatText ecWords;", "r.config.combat.ecWords = ReadCombatText(cfg, kCombatEcWordsKey, r);"},
	{"ecfx", "CombatSwitch ecfx;", "r.config.combat.ecfx = ReadCombatSwitch(cfg, kCombatEcfxKey, r);"},
	{"powerboost_stage", "CombatInt powerboostStage{3, Source::kAbsent};", "r.config.combat.powerboostStage = ReadCombatInt(cfg, kCombatPowerboostStageKey, 0, 3, 3, r);"},
	{"dronekill", "CombatSwitch dronekill{true, Source::kAbsent};", "r.config.combat.dronekill = ReadCombatSwitch(cfg, kCombatDronekillKey, r);"},
	{"dronekill_explosion", "CombatSwitch dronekillExplosion{true, Source::kAbsent};", "r.config.combat.dronekillExplosion = ReadCombatSwitch(cfg, kCombatDronekillExplosionKey, r);"},
	{"dronekill_hold", "CombatSwitch dronekillHold{kDronekillHoldDefault, Source::kAbsent};", "r.config.combat.dronekillHold = ReadCombatSwitch(cfg, kCombatDronekillHoldKey, r, CombatConfig::kDronekillHoldDefault);"},
	{"dronemuzzle", "CombatSwitch dronemuzzle{true, Source::kAbsent};", "r.config.combat.dronemuzzle = ReadCombatSwitch(cfg, kCombatDronemuzzleKey, r);"},
	{"droneguard", "CombatSwitch droneguard;", "r.config.combat.droneguard = ReadCombatSwitch(cfg, kCombatDroneguardKey, r);"},
	{"droneguard_stage1", "CombatSwitch droneguardStage1{false, Source::kAbsent};", "r.config.combat.droneguardStage1 = ReadCombatSwitch(cfg, kCombatDroneguardStage1Key, r, /*fallback=*/false);"},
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
	// the one record that says so, written once by the normal step, names all six
	if !strings.Contains(table, "LogRemoved") || !strings.Contains(table, "combat_install_removed") {
		t.Error("combat_install.cpp does not write the combat_install_removed record that names the modules it does not install")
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

func TestTheCatModulesKeysAreStillParsedWithTheirDefaults(t *testing.T) {
	header, reader, schema := read(t, "src/quest/sentinel/quest_config.h"), read(t, "src/quest/sentinel/quest_config.cpp"), read(t, "src/core/nevr_config.cpp")
	for _, k := range removedCatKeys {
		if !strings.Contains(header, k.field) {
			t.Errorf("quest_config.h lacks the CombatConfig field %q for combat.%s", k.field, k.key)
		}
		if !strings.Contains(reader, k.reader) {
			t.Errorf("quest_config.cpp lacks the reader line %q for combat.%s", k.reader, k.key)
		}
		if !strings.Contains(schema, `"`+k.key+`"`) {
			t.Errorf("KnownSections must still list combat.%s", k.key)
		}
	}
}

func TestTheExampleConfigSaysTheCatModulesAreNotInstalledAndDocumentsNoKeyOfTheirs(t *testing.T) {
	example := read(t, "docs/reference/example-config.yaml")
	if !strings.Contains(example, "Not installed in this build: the EchoCombat client modules ec, ecfx, powerboost, dronekill and dronemuzzle") {
		t.Error("the example config does not say the EchoCombat client modules are not installed in this build")
	}
	// the note's key list, as one line: every key of the six, in this order
	var keys []string
	for _, k := range removedCatKeys {
		keys = append(keys, k.key)
	}
	list := "(" + strings.Join(keys[:len(keys)-1], ", ") + " and " + keys[len(keys)-1] + ")"
	if joined := strings.ReplaceAll(example, "\n  # ", " "); !strings.Contains(joined, list) {
		t.Errorf("the example config's not-installed note does not list the keys %s", list)
	}
	if !strings.Contains(example, "`combat_install_removed`") {
		t.Error("the example config does not name the combat_install_removed record")
	}
	for _, k := range removedCatKeys {
		// a documented key line (`  # <key>: ...`) would present the key as one that does something
		if strings.Contains(example, "\n  # "+k.key+":") {
			t.Errorf("the example config documents combat.%s as a key with an effect", k.key)
		}
	}
}
