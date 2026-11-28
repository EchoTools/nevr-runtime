package gameharness

import "fmt"

// WithoutStep returns the scenario with the one step named name removed, and nothing else changed. The name must match exactly
// one step: none, or two, is refused, so a variant never drops a step by accident. The stock variant of the B1 scenario is this
// with the EquipInit binding wait (game-harness -without-step), so the stock run differs from the B1 run by that step alone.
func WithoutStep(sc Scenario, name string) (Scenario, error) {
	var kept []Step
	matched := 0
	for _, s := range sc.Steps {
		if s.Name == name {
			matched++
			continue
		}
		kept = append(kept, s)
	}
	if matched != 1 {
		return Scenario{}, fmt.Errorf("-without-step %q matches %d steps of %s, want exactly 1", name, matched, sc.Name)
	}
	sc.Steps = kept
	return sc, nil
}
