package gameharness

import (
	"reflect"
	"testing"
)

// The EquipInit binding wait of the B1 scenario: the one step the stock variant drops (game-harness -without-step).
const b1BindingWait = "the EquipInit binding is installed (the whole log)"

// TestWithoutStepDropsTheNamedStepAndNothingElse pins the stock variant: the B1 scenario with the binding wait removed has the
// same steps, in the same order, each unchanged, and the same name and join.
func TestWithoutStepDropsTheNamedStepAndNothingElse(t *testing.T) {
	t.Parallel()
	b1, err := ParseScenario(b1Source(t))
	if err != nil {
		t.Fatalf("parsing the B1 scenario: %v", err)
	}
	got, err := WithoutStep(b1, b1BindingWait)
	if err != nil {
		t.Fatalf("WithoutStep: %v", err)
	}
	var want []Step
	for _, s := range b1.Steps {
		if s.Name != b1BindingWait {
			want = append(want, s)
		}
	}
	if !reflect.DeepEqual(got.Steps, want) {
		t.Fatalf("steps without the binding wait differ from the B1 steps without it:\ngot:  %+v\nwant: %+v", got.Steps, want)
	}
	if got.Name != b1.Name || got.Join != b1.Join {
		t.Fatalf("the variant changed the name or join: %q/%q, want %q/%q", got.Name, got.Join, b1.Name, b1.Join)
	}
	if len(b1.Steps) != len(got.Steps)+1 {
		t.Fatalf("the variant has %d steps, want the B1 scenario's %d less one", len(got.Steps), len(b1.Steps))
	}
}

// TestWithoutStepRefusesAStepNameThatIsNotExactlyOnce: a name that matches no step, or two, is refused rather than dropping
// nothing or dropping two steps.
func TestWithoutStepRefusesAStepNameThatIsNotExactlyOnce(t *testing.T) {
	t.Parallel()
	sc := Scenario{Name: "two", Steps: []Step{{Name: "a"}, {Name: "a"}, {Name: "b"}}}
	if _, err := WithoutStep(sc, "absent"); err == nil {
		t.Fatal("a name no step has was accepted")
	}
	if _, err := WithoutStep(sc, "a"); err == nil {
		t.Fatal("a name two steps share was accepted")
	}
	got, err := WithoutStep(sc, "b")
	if err != nil || len(got.Steps) != 2 {
		t.Fatalf("a name one step has: steps %v, err %v", got.Steps, err)
	}
}
