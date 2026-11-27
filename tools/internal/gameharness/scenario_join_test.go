package gameharness

import (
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
