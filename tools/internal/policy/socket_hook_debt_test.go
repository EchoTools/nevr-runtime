package policy

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// debtWindowLines is how many lines above a hook site its debt row may sit: the comment block that names the rule.
const debtWindowLines = 6

// debtMarker is what each socket-hook site must name: the ADR and the rule its departure is declared under (ADR 0051
// rule 5, written debt).
const debtMarker = "ADR 0051"

// TestEcSocketHookSitesCarryTheirDebtRow holds the Quest EchoCombat socket hooks to ADR 0051's written debt: each site
// that installs a hook on sendto, recvfrom or the game's WriteLogV, or sends a datagram of ours on the game's socket,
// names ADR 0051 within debtWindowLines lines above it. ADR 0051 rule 5 requires the debt row beside the departure.
func TestEcSocketHookSitesCarryTheirDebtRow(t *testing.T) {
	path := filepath.Join(repoRoot(t), "src", "quest", "combat", "ec.cpp")
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	lines := strings.Split(string(data), "\n")
	sites := []string{
		"InstallOne<RecvThunk>",
		"InstallOne<SendThunk>",
		`LogHook("writelogv"`,
		"void SendPacket(",
	}
	seen := make(map[string]int, len(sites))
	for i, line := range lines {
		for _, site := range sites {
			if !strings.Contains(line, site) {
				continue
			}
			seen[site]++
			from := max(0, i-debtWindowLines)
			if !strings.Contains(strings.Join(lines[from:i+1], "\n"), debtMarker) {
				t.Errorf("%s:%d: %q has no %q debt row within %d lines above it", path, i+1, site, debtMarker, debtWindowLines)
			}
		}
	}
	for _, site := range sites {
		if seen[site] == 0 {
			t.Errorf("%s: no line holds %q, so this test no longer checks its site", path, site)
		}
	}
}
