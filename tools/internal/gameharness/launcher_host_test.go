package gameharness

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// launcherScript is the repository's launch-client.sh, read from its place beside tools/.
const launcherScript = "../../../launch-client.sh"

// runtimeDeploy is the line that puts the run's nevr-runtime.dll into the nEVR root (ADR 0012). The launcher still deploys the
// runtime; it is the host that must stay the install's own.
const runtimeDeploy = `cp -v "$RUNTIME_DLL" "$NEVR_ROOT_DIR/nevr-runtime.dll"`

// writesGameHost matches a line that copies, moves or redirects into the game folder's BugSplat64.dll. A comment never matches.
// It is deliberately wide: a copy that names the game folder's host is read for review, even one that only reads it.
var writesGameHost = regexp.MustCompile(`^[^#\n]*(\bcp\b|\bmv\b|>)[^#\n]*GAME_DIR/BugSplat64\.dll`)

// TestLauncherLeavesTheInstallsHostAlone is the source guard of ruling 7bl (option c, nevr-pm, 2026-11-25): launch-client.sh
// deploys the runtime into the nEVR root and never writes the run copy's BugSplat64.dll, so a run loads the install's own
// shipped host. It fails on a line that copies or moves a host into the game folder, and on a launcher that no longer
// deploys the runtime.
func TestLauncherLeavesTheInstallsHostAlone(t *testing.T) {
	t.Parallel()
	src, err := os.ReadFile(filepath.FromSlash(launcherScript))
	if err != nil {
		t.Fatalf("reading the launcher: %v", err)
	}
	var hits []string
	for i, line := range strings.Split(string(src), "\n") {
		if writesGameHost.MatchString(line) {
			hits = append(hits, fmt.Sprintf("%d: %s", i+1, line))
		}
	}
	if len(hits) != 0 {
		t.Fatalf("launch-client.sh writes the game folder's BugSplat64.dll (ruling 7bl):\n%s", strings.Join(hits, "\n"))
	}
	if !strings.Contains(string(src), runtimeDeploy) {
		t.Fatalf("launch-client.sh no longer deploys the runtime into the nEVR root: want the line %q", runtimeDeploy)
	}
}
