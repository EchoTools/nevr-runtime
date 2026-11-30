package combatwiring

import (
	"strings"
	"testing"
)

// exactLineCount counts the lines of src that are, once trimmed, exactly want.
func exactLineCount(src, want string) int {
	n := 0
	for _, line := range strings.Split(src, "\n") {
		if strings.TrimSpace(line) == want {
			n++
		}
	}
	return n
}

// #2805: dot_trigger::Register() and the translocator fix's Register() are documented as called from combat.cpp, and nothing
// called them. Each is called once, behind its gate: dot_trigger gates on the script hook table, not a combat group, so it is
// ungated beside dot_script; the translocator fix (its PC binding, src/runtime/combat/bindings/loc_script.cpp, #2242 H-LOC) writes
// cells that only VeilNet fills and that the cells gate checked, so it is called under veil. The lines are compared whole, so a
// gate added or removed on either call fails, and the translocator fix is registered only through its binding.
func TestTheDotTriggerAndLocFixRegisterBehindTheirGates(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	if n := exactLineCount(src, "dot_trigger::Register();"); n != 1 {
		t.Errorf("combat.cpp has the ungated line dot_trigger::Register(); %d times, want 1", n)
	}
	const gated = "if (veil) loc_script_binding::Register();"
	if n := exactLineCount(src, gated); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", gated, n)
	}
	if n := exactLineCount(src, "loc_script_binding::Register();"); n != 0 {
		t.Errorf("combat.cpp calls loc_script_binding::Register(); ungated (%d lines), want it only under veil", n)
	}
	if n := strings.Count(src, "loc_script::Register("); n != 0 {
		t.Errorf("combat.cpp calls loc_script::Register (%d times); the translocator fix is registered through loc_script_binding::Register", n)
	}
}
