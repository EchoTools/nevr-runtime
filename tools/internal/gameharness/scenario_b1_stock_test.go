package gameharness

import (
	"os"
	"reflect"
	"testing"
)

// The stock variant of the B1 scenario (J2149): the same steps, in order, without the EquipInit binding wait, and its own name.
// It is the scenario the stock run (combat.equip_init off) reads, so the two differ by that one step and nothing else.
const (
	b1StockScenarioPath = "../../scenario/scenarios/b1_tac_mod_stock.yaml"
	b1BindingWaitName   = "the EquipInit binding is installed (the whole log)"
)

// TestB1StockVariantIsB1WithoutTheBindingWait pins that the stock variant differs from the B1 scenario by its name and by the
// EquipInit binding wait only: every other step is the same step, with the same kind and the same spec, in the same order.
func TestB1StockVariantIsB1WithoutTheBindingWait(t *testing.T) {
	t.Parallel()
	b1Src, err := os.ReadFile(b1ScenarioPath)
	if err != nil {
		t.Fatalf("reading the B1 scenario: %v", err)
	}
	stockSrc, err := os.ReadFile(b1StockScenarioPath)
	if err != nil {
		t.Fatalf("reading the stock variant: %v", err)
	}
	b1, err := ParseScenario(string(b1Src))
	if err != nil {
		t.Fatalf("parsing the B1 scenario: %v", err)
	}
	stock, err := ParseScenario(string(stockSrc))
	if err != nil {
		t.Fatalf("parsing the stock variant: %v", err)
	}
	if stock.Name != "b1_tac_mod_stock" {
		t.Fatalf("stock variant name %q, want b1_tac_mod_stock", stock.Name)
	}
	if stock.Join != b1.Join {
		t.Fatalf("stock variant join %q, B1 join %q: they must match", stock.Join, b1.Join)
	}
	var want []Step
	dropped := 0
	for _, s := range b1.Steps {
		if s.Name == b1BindingWaitName {
			dropped++
			continue
		}
		want = append(want, s)
	}
	if dropped != 1 {
		t.Fatalf("the B1 scenario has %d binding waits, want exactly 1", dropped)
	}
	if !reflect.DeepEqual(stock.Steps, want) {
		t.Fatalf("the stock variant's steps differ from the B1 steps without the binding wait:\nstock: %+v\nwant:  %+v", stock.Steps, want)
	}
}
