package gameharness

import (
	"fmt"
	"os"
	"strings"
	"testing"
)

// The B1 tac-mod scenario file (#2876), read from the tools tree (this package sits two levels below tools/).
const b1ScenarioPath = "../../scenario/scenarios/b1_tac_mod.yaml"

// The console lines the game writes during pass 0, as the fake writes them. The pass records line and the selected line are the
// U2 records (src/runtime/combat/pass_records.h); the local record lines are the U5 equipment probe's.
const (
	b1Install   = "2026-11-27T12:39:00.000Z [NEVR.COMBAT] hook applied module=equip_init name=EquipInit va=0x140cf5e60 rva=0xcf5e60\n"
	b1InGame    = "2026-11-27T12:40:00.000Z [NETGAME] NetGame switching state (from ready for game, to in game)\n"
	b1PassStart = "2026-11-27T12:40:05.000Z [NEVR.SCENARIO] pass start n=0\n"
	b1Before    = "2026-11-27T12:40:06.000Z [NEVR.SCENARIO] local equipment record: role=client phase=before tac_mod=0xe32dc7c9d4804fb5 source=local record\n"
	b1After     = "2026-11-27T12:40:08.900Z [NEVR.SCENARIO] local equipment record: role=client phase=after tac_mod=0xe32dc7c9d4804fb5 source=local record\n"
	b1Selected  = "2026-11-27T12:40:08.950Z [NEVR.COMBAT] module=veilnet selected: UMBRAL VEIL (smoke)\n"
	b1Records   = "2026-11-27T12:40:08.960Z [NEVR.COMBAT] module=veilnet pass records: uses V=12 P=0 T=0 O=0 skipped=0\n"
	b1PassEnd   = "2026-11-27T12:40:09.000Z [NEVR.SCENARIO] pass end n=0\n"
)

// The step names of the B1 scenario, in order.
var b1StepNames = []string{
	"client is in game after the invite join",
	"the EquipInit binding is installed (the whole log)",
	"select the UMBRAL VEIL tac mod",
	"pass 0 starts",
	"pass 0 starts, the marker is written",
	"pass 0 reads the local record before",
	"pass 0, the local record before the pass",
	"pass 0 reads the local record after",
	"pass 0, the local record after the pass",
	"pass 0 ends",
	"pass 0 selected tac mod",
	"pass 0 records, uses by type and skips",
	"pass 0 ends, the marker is written",
}

// b1Endpoint plays the game's side of pass 0: each control op writes the lines the game writes when it runs, after the mark the
// engine took before it sent the op. The local record lines come only from read_local_equip (the probe), as in the game. Ops
// other than the B1 ones have no reply here.
type b1Endpoint struct {
	f       *fakeEnv
	records string // the pass records line the game writes at the pass end
}

// Send writes an op's lines to the console and answers ok.
func (b *b1Endpoint) Send(command map[string]any) (map[string]any, error) {
	switch {
	case command["op"] == "select_tac_mod":
	case command["op"] == "read_local_equip" && command["phase"] == "before":
		b.f.console.text += b1Before
	case command["op"] == "read_local_equip" && command["phase"] == "after":
		b.f.console.text += b1After
	case command["op"] == "pass_mark" && command["edge"] == "start":
		b.f.console.text += b1PassStart
	case command["op"] == "pass_mark" && command["edge"] == "end":
		b.f.console.text += b1Selected + b.records + b1PassEnd
	default:
		return nil, fmt.Errorf("the B1 fake has no reply for %v", command)
	}
	return map[string]any{"ok": true}, nil
}

// b1Source reads the B1 scenario file.
func b1Source(t *testing.T) string {
	t.Helper()
	body, err := os.ReadFile(b1ScenarioPath)
	if err != nil {
		t.Fatal(err)
	}
	return string(body)
}

// b1Run runs the scenario's steps on the good lines: the console starts with the control port line and the in-game line.
func b1Run(t *testing.T, src string) ([]StepOutcome, bool) {
	t.Helper()
	return b1RunRecords(t, src, b1Records)
}

// b1RunRecords is b1Run with the pass records line the game writes at the pass end given.
func b1RunRecords(t *testing.T, src, records string) ([]StepOutcome, bool) {
	t.Helper()
	sc, err := ParseScenario(src)
	if err != nil {
		t.Fatal(err)
	}
	f := newFakeEnv(fmt.Sprintf("[NEVR.SCENARIO] control listening on 127.0.0.1:%d\n", testPort) + b1Install + b1InGame)
	ep := &b1Endpoint{f: f, records: records}
	env := f.env()
	env.Dial = func(int) (Endpoint, error) { return ep, nil }
	return RunSteps(sc, env)
}

// b1Mutate changes one expected value of the file. from must appear exactly once in it, so the copy differs from the file in
// that one value.
func b1Mutate(t *testing.T, from, to string) string {
	t.Helper()
	src := b1Source(t)
	if n := strings.Count(src, from); n != 1 {
		t.Fatalf("%q appears %d times in the scenario, want once", from, n)
	}
	return strings.Replace(src, from, to, 1)
}

// b1RedAt checks that the steps before the named one passed, and that the named one is red.
func b1RedAt(t *testing.T, out []StepOutcome, ok bool, name string) StepOutcome {
	t.Helper()
	if ok {
		t.Fatalf("the run is green, want red at %q: %+v", name, out)
	}
	for _, o := range out {
		if o.Name == name {
			if o.Result != StepFail {
				t.Fatalf("step %q is %s, want fail: %+v", name, o.Result, o)
			}
			return o
		}
		if o.Result != StepPass {
			t.Fatalf("an earlier step %q is %s, want the red one to be %q: %+v", o.Name, o.Result, name, out)
		}
	}
	t.Fatalf("no step named %q in %+v", name, out)
	return StepOutcome{}
}

// TestTheB1ScenarioJoinsByInviteAndReadsPassZeroInOrder: the file's join, name and steps, in the order the pass is read.
func TestTheB1ScenarioJoinsByInviteAndReadsPassZeroInOrder(t *testing.T) {
	sc, err := ParseScenario(b1Source(t))
	if err != nil {
		t.Fatal(err)
	}
	if sc.Name != "b1_tac_mod" || sc.Join != JoinInvite {
		t.Fatalf("name %q, join %q: want b1_tac_mod with the invite join", sc.Name, sc.Join)
	}
	if len(sc.Steps) != len(b1StepNames) {
		t.Fatalf("%d steps, want %d: %v", len(sc.Steps), len(b1StepNames), sc.Steps)
	}
	for i, s := range sc.Steps {
		if s.Name != b1StepNames[i] {
			t.Errorf("step %d is %q, want %q", i+1, s.Name, b1StepNames[i])
		}
	}
}

// TestTheB1PassZeroIsGreenOnTheGoodLines: on the lines the PORT build writes, every step of the file passes.
func TestTheB1PassZeroIsGreenOnTheGoodLines(t *testing.T) {
	out, ok := b1Run(t, b1Source(t))
	if !ok {
		t.Fatalf("the run is red on the good lines: %+v", out)
	}
	for _, o := range out {
		if o.Result != StepPass {
			t.Errorf("step %q is %s: %+v", o.Name, o.Result, o)
		}
	}
}

// TestAWrongSelectedTacModIsRedAtPassZero: the must-fail copy. A wrong expected tac mod comes back red at the step that reads it,
// naming pass 0.
func TestAWrongSelectedTacModIsRedAtPassZero(t *testing.T) {
	out, ok := b1Run(t, b1Mutate(t, "selected: UMBRAL VEIL", "selected: POINT"))
	o := b1RedAt(t, out, ok, "pass 0 selected tac mod")
	if !strings.Contains(o.Detail, "selected: POINT") {
		t.Fatalf("the red step does not name the expected tac mod: %+v", o)
	}
}

// TestAWrongSkipCountIsRedAtPassZero: the must-fail copy for the skip count. A pass that the file expects with one skip more than
// the game writes is red at its records step, naming pass 0.
func TestAWrongSkipCountIsRedAtPassZero(t *testing.T) {
	out, ok := b1Run(t, b1Mutate(t, "P=0 T=0 O=0 skipped=0", "P=0 T=0 O=0 skipped=1"))
	o := b1RedAt(t, out, ok, "pass 0 records, uses by type and skips")
	if !strings.Contains(o.Detail, "skipped=1") {
		t.Fatalf("the red step does not name the expected skip count: %+v", o)
	}
}

// TestAPassTheRuleRefusesIsRedAtPassZero: the PORT rule on the game's own lines. A pass in which the game counts a skip, or a use
// of a type other than the selected one, is red at its records step; the file is not changed.
func TestAPassTheRuleRefusesIsRedAtPassZero(t *testing.T) {
	cases := []struct{ name, from, to string }{
		{"a skip", "skipped=0", "skipped=1"},
		{"a point use", "P=0", "P=1"},
		{"a teleport use", "T=0", "T=1"},
		{"an overcharge use", "O=0", "O=1"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			records := strings.Replace(b1Records, c.from, c.to, 1)
			if records == b1Records {
				t.Fatalf("the records line has no %q to change", c.from)
			}
			out, ok := b1RunRecords(t, b1Source(t), records)
			b1RedAt(t, out, ok, "pass 0 records, uses by type and skips")
		})
	}
}
