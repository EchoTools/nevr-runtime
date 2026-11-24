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

// #2805: dot_trigger::Register() and loc_script::Register() are documented as called from combat.cpp, and nothing called them.
// Each is called once, behind the gate its header names: dot_trigger gates on the script hook table, not a combat group, so it
// is ungated beside dot_script; loc_script writes cells that only VeilNet fills and that the cells gate checked, so it is called
// under veil. The lines are compared whole, so a gate added or removed on either call fails.
func TestTheDotTriggerAndLocFixRegisterBehindTheirGates(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	if n := exactLineCount(src, "dot_trigger::Register();"); n != 1 {
		t.Errorf("combat.cpp has the ungated line dot_trigger::Register(); %d times, want 1", n)
	}
	if n := exactLineCount(src, "if (veil) loc_script::Register();"); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", "if (veil) loc_script::Register();", n)
	}
	if n := exactLineCount(src, "loc_script::Register();"); n != 0 {
		t.Errorf("combat.cpp calls loc_script::Register(); ungated (%d lines), want it only under veil", n)
	}
}
