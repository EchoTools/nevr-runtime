package gameharness

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

// The port proof of the 26 social scenarios (ADR 0044 rule 14, ADR 0052 decision 1): testdata/portproof.json holds, for each scenario
// file, a canned world (the console lines the game writes before each step, and the control endpoint's reply to each step) and what
// the Python runner's Run.do answered on it (python3 3.14, run_scenario.py at the commit that added the file, on a fake clock), for
// the passing world and for variants of it: a step's evidence is missing, a fatal line is logged in its place, or the game exits at
// that step. The Go engine replays each world and must answer the same, step by step.
//
// The world's lines were made by a generator that builds a string each log pattern matches and a state each state_until check holds
// on (it asserts both with Python's own re and state_matches), so the passing world is a run of the scenario with the evidence the
// scenario asks for, and the variants are that run with one piece of it taken away.

// What the generator wrote into every console and what it did to a variant, mirrored here.
const (
	canonPortLine = "[NEVR.SCENARIO] control listening on 127.0.0.1:38015"
	canonFatal    = "[NEVR.FATAL] canned fatal line"
	// deadAfter is the fake time after which the game is gone, so that a wait with no timeout ends.
	deadAfter = 600 * time.Second
	// minRuns is how many runs the golden holds at least (26 files, a passing world and three variants for each step that expects).
	minRuns = 900
	// backrefStep is the one step Go cannot run (KNOWN-WRONG #2921).
	backrefFile = "ui_text.yaml"
	backrefStep = "it was written on the game-loop thread"
)

var canonNoise = []string{
	"NetGame switching state (from loading, to in game)", "warn first noise", "error second noise", "warn third noise", "warn fourth noise",
}

type canonRun struct {
	Variant struct {
		Kind string  `json:"kind"`
		Step *int    `json:"step"`
		Text *string `json:"text"`
	} `json:"variant"`
	Python []canonOutcome `json:"python"`
}

type canonOutcome struct {
	Name   string `json:"name"`
	Result string `json:"result"`
	Detail string `json:"detail"`
}

type canonScenario struct {
	File  string `json:"file"`
	World struct {
		Kinds   []string         `json:"kinds"`
		Before  [][]string       `json:"before"`
		Replies []map[string]any `json:"replies"`
	} `json:"world"`
	Runs []canonRun `json:"runs"`
}

// vary applies the variant to a copy of the world, as the generator does.
func vary(c canonScenario, r canonRun) (before [][]string, replies []map[string]any, exitStep int) {
	exitStep = -1
	before = make([][]string, len(c.World.Before))
	for i, l := range c.World.Before {
		before[i] = append([]string(nil), l...)
	}
	replies = append([]map[string]any(nil), c.World.Replies...)
	if r.Variant.Kind == "pass" {
		return
	}
	i := *r.Variant.Step
	empty := map[string]any{"ok": true}
	switch r.Variant.Kind {
	case "missing":
		before[i] = nil
	case "fatal":
		before[i] = []string{canonFatal}
		if r.Variant.Text != nil {
			before[i] = []string{*r.Variant.Text}
		}
	case "exit":
		before[i] = nil
		exitStep = i
	}
	if c.World.Kinds[i] == KindStateUntil {
		replies[i] = empty
	}
	return
}

// worldEndpoint answers each command with the canned reply of the step that runs.
type worldEndpoint struct {
	replies []map[string]any
	cur     *int
}

func (w worldEndpoint) Send(map[string]any) (map[string]any, error) {
	r := w.replies[*w.cur]
	if r == nil {
		return map[string]any{"ok": true}, nil
	}
	body, err := json.Marshal(r)
	if err != nil {
		return nil, err
	}
	var copied map[string]any
	dec := json.NewDecoder(bytes.NewReader(body))
	dec.UseNumber()
	if err := dec.Decode(&copied); err != nil {
		return nil, err
	}
	return copied, nil
}

func replay(t *testing.T, sc Scenario, c canonScenario, r canonRun) []StepOutcome {
	t.Helper()
	before, replies, exitStep := vary(c, r)
	console := &fakeConsole{text: strings.Join(canonNoise, "\n") + "\n" + canonPortLine + "\n"}
	now := time.Unix(0, 0)
	start := now
	cur := 0
	env := StepEnv{
		Console: console,
		Clock:   Clock{Now: func() time.Time { return now }, Sleep: func(d time.Duration) { now = now.Add(d) }},
		Alive:   func() bool { return now.Sub(start) < deadAfter && cur != exitStep },
		Dial:    func(int) (Endpoint, error) { return worldEndpoint{replies: replies, cur: &cur}, nil },
		Progress: func(i int, _ Step) {
			cur = i
			for _, l := range before[i] {
				console.text += l + "\n"
			}
		},
	}
	out, _ := RunSteps(sc, env)
	return out
}

// atEnd reports that the decoder has nothing but whitespace left.
func atEnd(d *json.Decoder) bool {
	var rest any
	return d.Decode(&rest) == io.EOF
}

// sameDetail compares a passing step's detail: a reply is JSON, which Python wrote with spaces after its separators and Go without.
func sameDetail(py, got string) bool {
	if py == got {
		return true
	}
	var a, b any
	da, db := json.NewDecoder(strings.NewReader(py)), json.NewDecoder(strings.NewReader(got))
	da.UseNumber()
	db.UseNumber()
	return da.Decode(&a) == nil && db.Decode(&b) == nil && atEnd(da) && atEnd(db) && reflect.DeepEqual(a, b)
}

// portedFiles are the scenario files the port proof covers. A file that declares a join (join_in_game.yaml) has no Python run to
// replay: the Python runner has no join, and that file is the game-harness command's own smoke test (ADR 0052, #2875). Every
// other file is ported.
func portedFiles(t *testing.T, files []string) []string {
	t.Helper()
	var ported []string
	for _, f := range files {
		text, err := os.ReadFile(f)
		if err != nil {
			t.Fatal(err)
		}
		if !strings.Contains("\n"+string(text), "\njoin:") {
			ported = append(ported, f)
		}
	}
	return ported
}

func TestEveryScenarioRunsOnCannedLogsAsThePythonRunnerRan(t *testing.T) {
	data, err := os.ReadFile("testdata/portproof.json")
	if err != nil {
		t.Fatal(err)
	}
	var all []canonScenario
	decodeNumbers(t, data, &all)
	files, err := filepath.Glob(filepath.Join(scenarioDir, "*.yaml"))
	if err != nil {
		t.Fatal(err)
	}
	if ported := portedFiles(t, files); len(ported) != len(all) {
		t.Fatalf("%d ported scenario files, %d canned scenarios", len(ported), len(all))
	}
	runs, compared, diverged := 0, 0, 0
	for _, c := range all {
		src, err := os.ReadFile(filepath.Join(scenarioDir, c.File))
		if err != nil {
			t.Fatal(err)
		}
		sc, err := ParseScenario(string(src))
		if err != nil {
			t.Fatalf("%s: %v", c.File, err)
		}
		if len(sc.Steps) != len(c.World.Kinds) {
			t.Fatalf("%s: %d steps, the golden has %d", c.File, len(sc.Steps), len(c.World.Kinds))
		}
		for _, r := range c.Runs {
			runs++
			got := replay(t, sc, c, r)
			limit := len(got)
			if c.File == backrefFile {
				limit = backrefIndex(t, sc)
			}
			for _, d := range diffRun(c.File, variantName(r), r.Python, got, limit) {
				diverged++
				t.Error(d)
			}
			compared += limit
			if diverged > maxReported {
				t.Fatal("too many divergences")
			}
			if c.File == backrefFile && allPassBefore(got, backrefIndex(t, sc)) {
				b := got[backrefIndex(t, sc)]
				if b.Result != StepFail || !strings.Contains(b.Detail, "is not a valid regular expression") {
					t.Errorf("%s %s: the backreference step is %s %q: when #2921 is fixed this exception goes", c.File, variantName(r), b.Result, b.Detail)
				}
			}
		}
	}
	if runs < minRuns || compared == 0 {
		t.Fatalf("%d runs, %d steps compared", runs, compared)
	}
}

func variantName(r canonRun) string {
	if r.Variant.Step == nil {
		return r.Variant.Kind
	}
	if r.Variant.Text != nil {
		return fmt.Sprintf("%s@%d(%s)", r.Variant.Kind, *r.Variant.Step, *r.Variant.Text)
	}
	return fmt.Sprintf("%s@%d", r.Variant.Kind, *r.Variant.Step)
}

// backrefIndex is the index of the step whose pattern has a backreference (#2921); Python ran it, Go cannot.
func backrefIndex(t *testing.T, sc Scenario) int {
	t.Helper()
	for i, s := range sc.Steps {
		if s.Name == backrefStep {
			return i
		}
	}
	t.Fatalf("no step %q", backrefStep)
	return 0
}

func allPassBefore(out []StepOutcome, n int) bool {
	for _, o := range out[:n] {
		if o.Result != StepPass {
			return false
		}
	}
	return true
}

func TestTheProgressHookIsCalledBeforeEachStepThatRunsAndNotForASkippedOne(t *testing.T) {
	f := newFakeEnv(portLine)
	env := f.env()
	var seen []string
	env.Progress = func(i int, s Step) { seen = append(seen, fmt.Sprintf("%d:%s", i, s.Name)) }
	sc, err := ParseScenario("name: t\nsteps:\n  - name: a\n    expect_log: {pattern: nope, timeout: 1}\n  - name: b\n    fire: {action: x}\n")
	if err != nil {
		t.Fatal(err)
	}
	RunSteps(sc, env)
	if !reflect.DeepEqual(seen, []string{"0:a"}) {
		t.Fatalf("%v", seen)
	}
}

func TestSameDetailComparesWholeJSONTextAndNotJustItsFirstValue(t *testing.T) {
	for _, c := range []struct {
		py, got string
		want    bool
	}{
		{`{"ok": true, "n": 5}`, `{"n":5,"ok":true}`, true},
		{`5 x`, `5 y`, false},
		{`{"a": 1} {"b": 2}`, `{"a":1}`, false},
		{`{"a":1}}`, `{"a":1}`, false},
		{"{\"a\":1}\n", `{"a":1}`, true},
		{`plain`, `plain`, true},
		{`plain`, `other`, false},
	} {
		if got := sameDetail(c.py, c.got); got != c.want {
			t.Errorf("sameDetail(%q, %q) = %v", c.py, c.got, got)
		}
	}
}

// diffRun lists where Go's outcomes differ from Python's in the first limit steps: a different number of steps, a different name or
// result, a failing step's different text, or a passing step's different detail.
func diffRun(file, variant string, py []canonOutcome, got []StepOutcome, limit int) []string {
	if len(got) != len(py) {
		return []string{fmt.Sprintf("%s %s: Go has %d outcomes, Python %d", file, variant, len(got), len(py))}
	}
	var out []string
	for i := 0; i < limit; i++ {
		p, g := py[i], got[i]
		if p.Name != g.Name || p.Result != g.Result || (p.Result == StepFail && p.Detail != g.Detail) || (p.Result == StepPass && !sameDetail(p.Detail, g.Detail)) {
			out = append(out, fmt.Sprintf("%s %s step %d %q:\n  python %s %q\n  go     %s %q", file, variant, i, p.Name, p.Result, p.Detail, g.Result, g.Detail))
		}
	}
	return out
}

func TestDiffRunSeesALengthANameAResultAndATextThatDiffer(t *testing.T) {
	py := []canonOutcome{{Name: "a", Result: StepPass, Detail: "x"}, {Name: "b", Result: StepFail, Detail: "why"}, {Name: "c", Result: StepSkip}}
	same := []StepOutcome{{Name: "a", Result: StepPass, Detail: "x"}, {Name: "b", Result: StepFail, Detail: "why"}, {Name: "c", Result: StepSkip}}
	if d := diffRun("f", "v", py, same, len(same)); len(d) != 0 {
		t.Fatalf("%v", d)
	}
	mutate := func(f func([]StepOutcome) []StepOutcome) []StepOutcome {
		return f(append([]StepOutcome(nil), same...))
	}
	for name, got := range map[string][]StepOutcome{
		"a step missing":   same[:lastButOne],
		"a step extra":     append(append([]StepOutcome(nil), same...), StepOutcome{Name: "d", Result: StepSkip}),
		"a name":           mutate(func(o []StepOutcome) []StepOutcome { o[0].Name = "z"; return o }),
		"a result":         mutate(func(o []StepOutcome) []StepOutcome { o[lastIndex].Result = StepFail; return o }),
		"a failure's text": mutate(func(o []StepOutcome) []StepOutcome { o[1].Detail = "other"; return o }),
		"a pass's detail":  mutate(func(o []StepOutcome) []StepOutcome { o[0].Detail = "y"; return o }),
	} {
		if d := diffRun("f", "v", py, got, len(py)); len(d) == 0 {
			t.Errorf("%s was not seen", name)
		}
	}
	if d := diffRun("f", "v", py, same[:lastButOne], 1); len(d) == 0 {
		t.Error("a missing step is not seen when the compared range is shorter")
	}
}

// The canned run of TestDiffRunSeesALengthANameAResultAndATextThatDiffer has three steps.
const (
	lastButOne = 2
	lastIndex  = 2
)
