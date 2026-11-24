package patchwiring

import (
	"strings"
	"testing"
)

// The demand resolve a dedicated server makes for each session (ResolveDemandForSession) takes its script registrar the way both boot
// paths do. Without it the gate has no registrar to claim a copy with, so a combat session's scripts are refused script_undelivered on
// that resolve (#2807).
const demandRegistrarLine = "config.registrar = nevr_cdn_scripts::PcRegistrar(dir, nevr_plugin_trust::ActiveMode() == nevr_plugin_trust::Mode::SignedOnly);"

func TestTheDemandResolveTakesTheSameScriptRegistrarAsTheBootPaths(t *testing.T) {
	c := code(t, pcStart)
	demand := functionBody(t, c, "SessionDemandOutcome ResolveDemandForSession(", pcStart)
	if n := strings.Count(demand, demandRegistrarLine); n != 1 {
		t.Errorf("%s: ResolveDemandForSession sets its script registrar %d times, want 1 (the line both boot paths set)", pcStart, n)
	}
	before(t, demand, "config.script_dir = GameScriptDir();", demandRegistrarLine)
}
