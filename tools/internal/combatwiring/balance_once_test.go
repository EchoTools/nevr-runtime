package combatwiring

import (
	"io/fs"
	"path/filepath"
	"strings"
	"testing"
)

// Defect #2971: the weapon balance is merged into mp_weapon_settings once per load on PC. The boot path registers the balance
// transform with one RegisterBalance call, and the transform merges the balance layers in one ApplyShippedValues call. Each is
// pinned to one occurrence. A second merge in the transform merges the balance twice in one load. A second registration adds a
// second transform, and OfferTransforms (src/runtime/patch/resource_override.cpp) serves a load from the first transform that
// accepts it, so the second runs only when the first refuses.

// registerBalanceCall is the boot path's call (src/runtime/lifecycle/boot.cpp). The definition and the declaration in combat.cpp
// and combat.h do not contain it.
const registerBalanceCall = "nevr_combat::RegisterBalance();"

// TestTheBalanceTransformIsRegisteredByOneCallOnly walks the runtime's C++ sources and headers, with their comments removed, and
// lists every call of RegisterBalance by the file it is in, one entry per call. Exactly one call, in the boot path, must be listed.
func TestTheBalanceTransformIsRegisteredByOneCallOnly(t *testing.T) {
	repo := root(t)
	var callers []string
	err := filepath.WalkDir(filepath.Join(repo, "src", "runtime"), func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			return nil
		}
		if ext := filepath.Ext(path); ext != ".cpp" && ext != ".h" {
			return nil
		}
		rel, err := filepath.Rel(repo, path)
		if err != nil {
			return err
		}
		rel = filepath.ToSlash(rel)
		for i := 0; i < strings.Count(code(t, rel), registerBalanceCall); i++ {
			callers = append(callers, rel)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	want := []string{"src/runtime/lifecycle/boot.cpp"}
	if !sameList(callers, want) {
		t.Errorf("RegisterBalance is called from %v, want exactly %v: a second call adds a second transform, which runs only when the first refuses a load", callers, want)
	}
}

// TestTheBalanceTransformMergesTheLayersOnce pins BalanceTransform to one merge call per load: its body calls
// balance::ApplyShippedValues once, and that call is the one that applies both balance layers.
func TestTheBalanceTransformMergesTheLayersOnce(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	transform := body(t, combat, "bool BalanceTransform(")
	if n := strings.Count(transform, "balance::ApplyShippedValues("); n != 1 {
		t.Errorf("BalanceTransform merges the balance %d times, want once:\n%s", n, transform)
	}
}

// sameList reports whether a and b hold the same strings in the same order.
func sameList(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}
