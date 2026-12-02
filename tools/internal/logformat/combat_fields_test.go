package logformat

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// TestCombatInstallPrintsNoConstantMedigunField pins Rule 19 (docs/standards/logging.md): MEDIGUN does not run in this release,
// so a `medigun=` field in the combat install's line is a constant and comes out of the line. The check reads the source,
// the line is a Log() format string, so a `medigun=` conversion can only be in the source as text.
func TestCombatInstallPrintsNoConstantMedigunField(t *testing.T) {
	root, err := filepath.Abs(filepath.Join("..", "..", ".."))
	if err != nil {
		t.Fatalf("repo root: %v", err)
	}
	src, err := os.ReadFile(filepath.Join(root, "src", "runtime", "combat", "combat.cpp"))
	if err != nil {
		t.Fatalf("read combat.cpp: %v", err)
	}
	for i, line := range strings.Split(string(src), "\n") {
		if strings.Contains(line, "medigun=") {
			t.Errorf("src/runtime/combat/combat.cpp:%d prints a medigun= field, which is constant in this release (Rule 19): %s", i+1, strings.TrimSpace(line))
		}
	}
}
