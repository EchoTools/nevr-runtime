package policy

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// debtWindowLines is how many lines above a hook site its debt row may sit: the comment block that names the rule.
const debtWindowLines = 6

// debtMarker is what each socket-hook site must name: ADR 0051 rule 5, the written debt its departure from rule 1 is declared under.
const debtMarker = "ADR 0051 rule 5"

// debtSite is one source file and the call keys that install a hook or send a datagram on the game's socket. Every line
// holding a key is a site; the key list is the set of call shapes the hooks use, so a new install of the same shape is
// checked too.
type debtSite struct {
	file string
	keys []string
}

// debtSites: the Quest EchoCombat socket hooks (libc sendto and recvfrom, our datagram on the game's socket) and the game's
// WriteLogV hook the Quest installs (InstallLogLib), and the PC server's broadcaster recvfrom wrapper hook (ADR 0051 rule 1;
// consequences). Other game hooks in ec.cpp (lobby settings, reload and unload of the equipment config) are not socket hooks
// and are not keyed here.
var debtSites = []debtSite{
	{"src/quest/combat/ec.cpp", []string{"InstallOne<RecvThunk>", "InstallOne<SendThunk>", `LogHook("writelogv"`, "= InstallLogLib(", "void SendPacket(", "InstallOne<LogVThunk<"}},
	{"src/runtime/patch/server_frame_wait.cpp", []string{"BROADCASTER_UDP_RECVFROM", "BROADCASTER_SEND_RECV_DRAIN"}},
	{"src/runtime/patch/peer_timeout_log.cpp", []string{"PatchDetour(&OriginalBroadcasterSend"}},
}

// TestSocketHookSitesCarryTheirDebtRow holds each site of debtSites to ADR 0051 rule 5: the marker sits within
// debtWindowLines lines above every line that holds a key, and every key still occurs in its file (a key that no longer
// occurs means this test no longer checks it).
func TestSocketHookSitesCarryTheirDebtRow(t *testing.T) {
	root := repoRoot(t)
	for _, site := range debtSites {
		path := filepath.Join(root, filepath.FromSlash(site.file))
		data, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		lines := strings.Split(string(data), "\n")
		seen := make(map[string]int, len(site.keys))
		for i, line := range lines {
			for _, key := range site.keys {
				if !strings.Contains(line, key) {
					continue
				}
				seen[key]++
				from := max(0, i-debtWindowLines)
				// The window stops at the nearest line above that holds another key of this file, so one marker cannot
				// cover two sites.
				for j := i - 1; j >= from; j-- {
					if holdsAnyKey(lines[j], site.keys) {
						from = j + 1
						break
					}
				}
				if !strings.Contains(strings.Join(lines[from:i+1], "\n"), debtMarker) {
					t.Errorf("%s:%d: %q has no %q debt row within %d lines above it", site.file, i+1, key, debtMarker, debtWindowLines)
				}
			}
		}
		for _, key := range site.keys {
			if seen[key] == 0 {
				t.Errorf("%s: no line holds %q, so this test no longer checks it", site.file, key)
			}
		}
	}
}

// holdsAnyKey reports whether a line holds one of the keys of a site.
func holdsAnyKey(line string, keys []string) bool {
	for _, key := range keys {
		if strings.Contains(line, key) {
			return true
		}
	}
	return false
}
