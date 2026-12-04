package combatwiring

import (
	"strings"
	"testing"
)

// #2998: on PC nothing reads the NEUTRON defer cell (EC page rva 0x2104E20) and nothing fills the queue at rva 0x2104DA0.
// ReVault, project echovr: an instruction search for an absolute address in 0x142104D00..0x142104FFF found none in all
// 1,041 binaries, and 0x142104DA0 lies in no mapped section of echovr.exe; in the tree, EnqueueWallFx has test callers only.
// So the follow update neither writes the cell nor runs the drain: it runs the drone's explosion replay alone.

const drainRules = "src/combat/drone/drone_fx_drain_rules.h"

func TestTheFollowUpdateWritesNoDeferCell(t *testing.T) {
	t.Parallel()
	src := code(t, followBinding)
	for _, banned := range []string{"kFxDeferRva", "FxDeferWrites", "kFxDeferOn", `#include "runtime/combat/wall_script.h"`} {
		if strings.Contains(src, banned) {
			t.Errorf("%s has %q: the defer cell is read by nothing on PC (#2998)", followBinding, banned)
		}
	}
	if strings.Contains(code(t, drainRules), "FxDeferWrites") {
		t.Errorf("%s defines FxDeferWrites again: the defer cell is read by nothing on PC (#2998)", drainRules)
	}
}

func TestTheFollowUpdateRunsTheReplayAndNoDrain(t *testing.T) {
	t.Parallel()
	run := body(t, code(t, drainRules), "inline void RunFollowFx(")
	if !strings.Contains(run, "drivers.DeathFxDue();") {
		t.Errorf("RunFollowFx no longer runs the explosion replay:\n%s", run)
	}
	if strings.Contains(run, "WallFxDue") {
		t.Errorf("RunFollowFx runs the NEUTRON drain, whose queue nothing fills on PC (#2998):\n%s", run)
	}
}
