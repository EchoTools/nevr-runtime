package main

import (
	"bytes"
	"encoding/json"
	"os"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/radpack"
	"github.com/EchoTools/nevr-runtime/tools/internal/scriptgate"
)

// The MEDIGUN cut (ORDER medigun-cut; POR 3.2 cuts MEDIGUN to v6.21.0; POR 4.14). The built set carries no MEDIGUN: no
// weapon-settings tuning for it, no heal-bubble row under its bubble, no attach row, script resource entry or script object
// for mp_combat_ability_medigun. The ids are written here as literals on purpose: the test must not read them from the
// code it checks.
const (
	cutMediScript uint64 = 0xb874a615800a8d42 // CSymbol64("mp_combat_ability_medigun"), fix_medigun.py:47 MEDI_SCRIPT
	cutMediBubble uint64 = 0x51ef178e73ccf82f // CSymbol64("echocombat_medigun_bubble"), fix_medigun.py:48
)

// keyOf is the record key of a type and a name. The ids above the signed 64-bit range are converted at run time, as the
// steps do (a constant int64 conversion of them does not compile).
func keyOf(typ, name uint64) radpack.Key {
	return radpack.Key{Type: int64(typ), Name: int64(name)}
}

// TestTheBuiltSetHasNoMedigun applies the production steps over the stock data and reads what they leave, in both client
// sets. Skipped without NEVR_STOCK_DATA, as the other stock tests are.
func TestTheBuiltSetHasNoMedigun(t *testing.T) {
	data := os.Getenv("NEVR_STOCK_DATA")
	if data == "" {
		t.Skip("NEVR_STOCK_DATA is not set (a stock PC data folder: manifests/ and packages/)")
	}
	p := newStockPack(t, data)
	for _, st := range stockSteps(t) {
		if err := st.Apply(p); err != nil {
			t.Fatalf("%s: %v", st.Name, err)
		}
	}
	for _, setID := range Sets {
		checkNoMedigun(t, setID, p.changes[setID])
	}
}

// checkNoMedigun reports each record of the built set that carries MEDIGUN: its equipment list, its weapon-settings tuning,
// its heal-bubble row, its attach row, its script resource entry and any resource named by its script id.
func checkNoMedigun(t *testing.T, setID string, changes map[radpack.Key][]byte) {
	t.Helper()
	for k := range changes {
		if k.Name == keyOf(0, cutMediScript).Name {
			t.Errorf("%s: %016x.%016x is changed: it is the MEDIGUN script's record", setID, uint64(k.Type), uint64(k.Name))
		}
	}
	if b, ok := changes[keyOf(jsonResourceType, equipmentName)]; ok {
		if bytes.Contains(bytes.ToLower(b), []byte(`"medigun"`)) {
			t.Errorf(`%s: mp_equipment lists "medigun"`, setID)
		}
	}
	if b, ok := changes[keyOf(jsonResourceType, weaponSettingsName)]; ok {
		if len(b) < jsonHeader {
			t.Fatalf("%s: mp_weapon_settings is %d bytes, shorter than its header", setID, len(b))
		}
		var doc struct {
			Ability map[string]json.RawMessage `json:"ability_properties"`
		}
		if err := json.Unmarshal(b[jsonHeader:], &doc); err != nil {
			t.Fatalf("%s: mp_weapon_settings: %v", setID, err)
		}
		if _, ok := doc.Ability["medigun"]; ok {
			t.Errorf("%s: mp_weapon_settings has ability_properties.medigun", setID)
		}
	}
	if b, ok := changes[keyOf(healBubbleTable, globalLevel)]; ok {
		tab, err := radpack.ParseRowTable(b)
		if err != nil {
			t.Fatalf("%s: heal-bubble table: %v", setID, err)
		}
		for i, r := range tab.Rows {
			if radpack.U64(r, 0) == cutMediBubble {
				t.Errorf("%s: heal-bubble table row %d is the MEDIGUN bubble", setID, i)
			}
		}
	}
	if b, ok := changes[keyOf(scriptTable, globalLevel)]; ok {
		tab, err := radpack.ParseRowTable(b)
		if err != nil {
			t.Fatalf("%s: script table: %v", setID, err)
		}
		for i, r := range tab.Rows {
			if radpack.U64(r, scriptgate.ScriptOffset) == cutMediScript {
				t.Errorf("%s: script table row %d attaches mp_combat_ability_medigun", setID, i)
			}
		}
	}
	if _, ok := changes[keyOf(uint64(scriptgate.ScriptType), cutMediScript)]; ok {
		t.Errorf("%s: the CScriptResource entry of mp_combat_ability_medigun is written", setID)
	}
}

// TestNoStepListsMedigunOnATerminal: MEDIGUN_SHOWN is False in Cat's tool (fix_medigun.py:45, :284-286), so gear_table never
// lists it. The equipment step's own entries and its output name no MEDIGUN. Moved here from steps_medigun_test.go, which the
// cut removed with the MEDIGUN steps.
func TestNoStepListsMedigunOnATerminal(t *testing.T) {
	for _, add := range equipmentAdds {
		for _, e := range add.entries {
			if strings.EqualFold(e.Name, "medigun") {
				t.Errorf("equipmentAdds lists %q in gear_table.%s", e.Name, add.list)
			}
		}
	}
	out, err := appendGear(jsonResource(`{"gear_table":{"weapons":[{"name":"w1"}],"ordnances":[]}}`))
	if err != nil || bytes.Contains(bytes.ToLower(out), []byte("medigun")) {
		t.Errorf("the equipment step's output names medigun: %v", err)
	}
}

// TestTheAttachOrdersHoldNoMedigunScript: no order the attach steps place rows by names mp_combat_ability_medigun, so no
// step can put its attach row in the global table.
func TestTheAttachOrdersHoldNoMedigunScript(t *testing.T) {
	for _, order := range [][]uint64{attachOrder, healAttachOrder} {
		for _, script := range order {
			if script == cutMediScript {
				t.Errorf("an attach order %x places mp_combat_ability_medigun", order)
			}
		}
	}
}

// TestNoProductionStepIsNamedForMedigun: the production list has no MEDIGUN step (the settings and bubble steps are cut).
func TestNoProductionStepIsNamedForMedigun(t *testing.T) {
	for _, st := range mustProductionSteps(t) {
		if strings.Contains(strings.ToLower(st.Name), "medigun") {
			t.Errorf("the production list has the step %q", st.Name)
		}
	}
}
