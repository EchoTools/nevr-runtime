package main

import (
	"testing"
)

// The B1 scenario file, from this package's directory (tools/cmd/game-harness), and the step -without-step drops in the stock
// variant (the EquipInit binding wait).
const (
	variantB1Path      = "../../scenario/scenarios/b1_tac_mod.yaml"
	variantBindingWait = "the EquipInit binding is installed (the whole log)"
)

// TestLoadScenarioVariantDropsTheNamedStepAndNoOther: -without-step drops exactly one step, the one named, and the name stays.
func TestLoadScenarioVariantDropsTheNamedStepAndNoOther(t *testing.T) {
	t.Parallel()
	full, err := loadScenarioVariant(variantB1Path, defaultWaitBudget, "")
	if err != nil {
		t.Fatalf("loading the B1 scenario: %v", err)
	}
	stock, err := loadScenarioVariant(variantB1Path, defaultWaitBudget, variantBindingWait)
	if err != nil {
		t.Fatalf("loading the stock variant: %v", err)
	}
	if len(stock.Steps) != len(full.Steps)-1 {
		t.Fatalf("the variant has %d steps, want the B1 scenario's %d less one", len(stock.Steps), len(full.Steps))
	}
	for _, s := range stock.Steps {
		if s.Name == variantBindingWait {
			t.Fatal("the variant still has the binding wait")
		}
	}
	if stock.Name != full.Name {
		t.Fatalf("the variant's scenario name %q, want %q", stock.Name, full.Name)
	}
}

// TestLoadScenarioVariantRefusesAnUnknownStepName: a name that matches no step is refused before a run starts.
func TestLoadScenarioVariantRefusesAnUnknownStepName(t *testing.T) {
	t.Parallel()
	if _, err := loadScenarioVariant(variantB1Path, defaultWaitBudget, "no such step"); err == nil {
		t.Fatal("a step name the scenario does not have was accepted")
	}
}
