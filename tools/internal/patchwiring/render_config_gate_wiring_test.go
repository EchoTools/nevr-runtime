package patchwiring

import (
	"strings"
	"testing"
)

// ADR 0022, "Decision (PCVR)": the reads at the pinned addresses happen after the function-address bytes validated. The class that does
// it, GatedReader, is tested natively (test_render_config.cpp); this pins the wiring, which only the shelved Wine test
// (test_render_config_hook.cpp) otherwise covers: the Collector reads through the gate, and the gate opens only after both prologue checks.
func TestTheRenderConfigCollectorReadsThroughAGateThatOpensAfterTheBothPrologueChecks(t *testing.T) {
	const hook = "src/runtime/patch/render_config_hook.cpp"
	c := read(t, hook)
	if !strings.Contains(c, "std::make_unique<Collector>(*g_gate,") {
		t.Errorf("%s: the Collector no longer reads through g_gate", hook)
	}
	before(t, c, "if (!applyOk || !selectorOk) return false;", "g_gate->Open(true);")
	if strings.Count(c, "g_gate->Open(true);") != 1 {
		t.Errorf("%s: the gate must be opened in exactly one place, after the prologue checks", hook)
	}
}
