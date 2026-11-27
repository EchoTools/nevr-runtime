package gameharness

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

func TestAScenarioMayDeclareAnInviteJoin(t *testing.T) {
	sc, err := ParseScenario("name: t\njoin: invite\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n")
	if err != nil || sc.Join != JoinInvite {
		t.Fatalf("join %q err %v", sc.Join, err)
	}
}

func TestAScenarioWithoutAJoinKeyHasNone(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n")
	if err != nil || sc.Join != "" {
		t.Fatalf("join %q err %v", sc.Join, err)
	}
}

func TestAJoinOtherThanInviteIsRefusedNamingWhatIsAccepted(t *testing.T) {
	for _, value := range []string{"party", "1", "{a: b}"} {
		_, err := ParseScenario("name: t\njoin: " + value + "\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n")
		if err == nil || !strings.Contains(err.Error(), "must be \""+JoinInvite+"\"") {
			t.Errorf("join: %s: err %v", value, err)
		}
	}
}

// TestTheJoinInGameScenarioIsTheInviteJoinAndOneInGameWait: the command's smoke test (join_in_game.yaml) declares the invite join
// and waits for the in-game line. The line is run 20261127T152436Z-invite-join's game log at 15:31:42.476Z.
func TestTheJoinInGameScenarioIsTheInviteJoinAndOneInGameWait(t *testing.T) {
	text, err := os.ReadFile(filepath.Join("..", "..", "scenario", "scenarios", "join_in_game.yaml"))
	if err != nil {
		t.Fatal(err)
	}
	sc, err := ParseScenario(string(text))
	if err != nil || sc.Join != JoinInvite || len(sc.Steps) != 1 || sc.Steps[0].Kind != KindWaitLog {
		t.Fatalf("join %q steps %+v err %v", sc.Join, sc.Steps, err)
	}
	pattern, _ := sc.Steps[0].Spec["pattern"].(string)
	re := regexp.MustCompile(pattern)
	const inGame = "2026-11-27T15:31:42.476Z info [EVR] [NETGAME] NetGame switching state (from ready for game, to in game)"
	const loading = "2026-11-27T15:31:41.000Z info [EVR] [NETGAME] NetGame switching state (from loading level, to in game)"
	if !re.MatchString(inGame) || re.MatchString(loading) {
		t.Errorf("pattern %q: in game %v, loading %v", pattern, re.MatchString(inGame), re.MatchString(loading))
	}
}
