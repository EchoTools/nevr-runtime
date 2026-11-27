package gameharness

import (
	"encoding/json"
	"os"
	"path/filepath"
	"reflect"
	"regexp"
	"strings"
	"testing"
	"unicode"

	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
)

// A scenario with every kind of expectation, and a console and replies on which it passes.
const (
	mustFailScenario = `name: t
steps:
  - name: boot
    wait_log: {pattern: 'ready (\d+)'}
  - name: go
    fire: {action: go}
  - name: line
    expect_log: {pattern: 'done \d+', timeout: 2}
  - name: joinable
    state_until: {party_joinable: true, timeout: 3}
  - name: members
    state_until: {party_members: 2, party_id: 5, timeout: 3}
  - name: text
    state_until: {path: name, contains: alpha, timeout: 3}
  - name: bits
    state_until: {path: flags, bits_set: 2, bits_clear: 1, timeout: 3}
  - name: equals
    state_until: {path: n, equals: 7, timeout: 3}
  - name: friend
    state_until: {friend: {id: 10, online: 1}, timeout: 3}
  - name: invitable
    state_until: {friend_invitable: 10, timeout: 3}
  - name: invites
    state_until: {invite_count: 1, invite_sender: 5, timeout: 3}
  - name: joining
    state_until: {party_joining: false, party_room: 7, timeout: 3}
`
	mustFailSteps    = 12
	fireIndex        = 1
	waitIndex        = 0
	expectIndex      = 2
	changedIndex     = 5
	mustFailBitIndex = 6
	logSteps         = 2
	firstStateIndex  = 3
	stateSteps       = 9
	expectTimeout    = 2
	stateTimeout     = 9
	heldIndex        = 2
	notHeldIndex     = 3
)

// passingState is a state the whole scenario's state_until steps hold on.
func passingState() map[string]any {
	return okReply(map[string]any{
		"party": map[string]any{"id": json.Number("5"), "joinable": true, "members": []any{json.Number("1"), json.Number("2")}, "joining": false, "room": json.Number("7")},
		"name":  "alpha beta", "flags": json.Number("2"), "n": json.Number("7"),
		"friends": []any{map[string]any{"id": json.Number("10"), "online": json.Number("1"), "invitable": json.Number("1")}},
		"invites": []any{map[string]any{"sender": json.Number("5")}},
	})
}

func mustFailEnv(t *testing.T) *fakeEnv {
	t.Helper()
	f := newFakeEnv(portLine + "ready 3\n")
	f.replies = []map[string]any{passingState()}
	// The game logs its answer to the fire while the expect waits for it.
	f.onSleep = func(int) {
		if !strings.Contains(f.console.text, "done 4") {
			f.console.text += "done 4\n"
		}
	}
	return f
}

func parseMustFail(t *testing.T) Scenario {
	t.Helper()
	sc, err := ParseScenario(mustFailScenario)
	if err != nil {
		t.Fatal(err)
	}
	if len(sc.Steps) != mustFailSteps {
		t.Fatalf("%d steps", len(sc.Steps))
	}
	return sc
}

func TestTheScenarioPassesOnTheConsoleAndStateItIsWrittenFor(t *testing.T) {
	out, ok := RunSteps(parseMustFail(t), mustFailEnv(t).env())
	if !ok {
		t.Fatalf("%+v", out)
	}
}

func TestEveryCopyIsRedOnItsOwnStepAndOnlyThere(t *testing.T) {
	sc := parseMustFail(t)
	copies, err := MustFailCopies(sc)
	if err != nil {
		t.Fatal(err)
	}
	if want := logSteps + stateSteps; len(copies) != want {
		t.Fatalf("%d copies, want %d: one for each of the two log steps (one literal each) and one for each state step", len(copies), want)
	}
	for _, c := range copies {
		out, ok := RunSteps(c.Scenario, mustFailEnv(t).env())
		v := JudgeMustFail(out, c.Index, c.StepName)
		if ok || !v.Held {
			t.Errorf("step %d %q: ok=%v verdict=%+v outcomes=%+v", c.Index, c.StepName, ok, v, out)
		}
		for i, o := range out {
			if i < c.Index && o.Result != StepPass {
				t.Errorf("step %d %q: step %d is %s", c.Index, c.StepName, i, o.Result)
			}
			if i > c.Index && o.Result != StepSkip {
				t.Errorf("step %d %q: step %d is %s", c.Index, c.StepName, i, o.Result)
			}
		}
	}
}

func TestACopyChangesOnlyTheNamedStepAndLeavesTheScenarioAlone(t *testing.T) {
	sc := parseMustFail(t)
	before, err := json.Marshal(sc)
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, changedIndex, ModeValue)
	if err != nil {
		t.Fatal(err)
	}
	after, _ := json.Marshal(sc)
	if string(before) != string(after) {
		t.Fatal("the scenario given was changed")
	}
	for i := range sc.Steps {
		same := reflect.DeepEqual(sc.Steps[i], c.Steps[i])
		if same == (i == changedIndex) {
			t.Errorf("step %d: same=%v", i, same)
		}
	}
	if c.Name != sc.Name {
		t.Error("the name changed")
	}
}

func TestTheWaitCopyEndsAtOnceWhereTheOriginalWaitsWithoutALimit(t *testing.T) {
	sc := parseMustFail(t)
	c, err := MustFailScenario(sc, waitIndex, ModeAllLiterals)
	if err != nil {
		t.Fatal(err)
	}
	if _, has := sc.Steps[waitIndex].Spec["timeout"]; has {
		t.Fatal("the fixture's wait has a timeout")
	}
	if got := c.Steps[waitIndex].Spec["timeout"]; got != int64(mustFailWait.Seconds()) {
		t.Errorf("timeout = %#v", got)
	}
	if got, _ := c.Steps[waitIndex].Spec["pattern"].(string); got == "" || strings.Contains(got, "ready") {
		t.Errorf("pattern = %#v: the literal text is still there", got)
	} else if _, err := regexp.Compile(got); err != nil {
		t.Errorf("pattern = %#v does not compile: %v", got, err)
	}
	f := mustFailEnv(t)
	out, _ := RunSteps(Scenario{Steps: c.Steps[:1]}, f.env())
	if out[0].Result != StepFail || !strings.HasPrefix(out[0].Detail, "no line matching /") {
		t.Fatalf("%+v", out)
	}
}

func TestAnExpectCopyKeepsItsOwnTimeout(t *testing.T) {
	c, err := MustFailScenario(parseMustFail(t), expectIndex, ModeLastLiteral)
	if err != nil {
		t.Fatal(err)
	}
	if c.Steps[expectIndex].Spec["timeout"] != int64(expectTimeout) {
		t.Errorf("%#v", c.Steps[expectIndex].Spec)
	}
}

func TestAStepThatExpectsNothingOfTheGameHasNoCopy(t *testing.T) {
	sc := parseMustFail(t)
	if _, err := MustFailScenario(sc, fireIndex, ModeValue); err == nil || !strings.Contains(err.Error(), "expects nothing of the game") {
		t.Errorf("err = %v", err)
	}
	for _, i := range []int{-1, mustFailSteps} {
		if _, err := MustFailScenario(sc, i, ModeValue); err == nil {
			t.Errorf("index %d taken", i)
		}
	}
	bad := Scenario{Steps: []Step{{Name: "s", Kind: KindStateUntil, Spec: map[string]any{"timeout": int64(1)}}}}
	if _, err := MustFailScenario(bad, 0, ModeValue); err == nil || !strings.Contains(err.Error(), "not one the runner knows") {
		t.Errorf("err = %v", err)
	}
	noPattern := Scenario{Steps: []Step{{Name: "s", Kind: KindWaitLog, Spec: map[string]any{"timeout": int64(1)}}}}
	if _, err := MustFailScenario(noPattern, 0, ModeAllLiterals); err == nil {
		t.Error("a wait with no pattern has a copy")
	}
}

func TestTheStateCopiesKeepTheirTimeoutAndSave(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    state_until: {party_joinable: true, timeout: 9, save: {pid: party.id}}\n")
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, 0, ModeValue)
	if err != nil {
		t.Fatal(err)
	}
	spec := c.Steps[0].Spec
	if spec["timeout"] != int64(stateTimeout) || spec["save"] == nil || spec["path"] != "party.joinable" || spec["equals"] != mustFailText {
		t.Errorf("%#v", spec)
	}
	if _, has := spec["party_joinable"]; has {
		t.Error("the original check stayed")
	}
}

func TestACopyOfEveryStepOfTheScenarioFilesCannotBeSatisfiedByAnyState(t *testing.T) {
	files, err := filepath.Glob(filepath.Join(scenarioDir, "*.yaml"))
	if err != nil || len(files) == 0 {
		t.Fatalf("no scenario files: %v", err)
	}
	var cases []goldenCase
	data, err := os.ReadFile("testdata/statecheck.json")
	if err != nil {
		t.Fatal(err)
	}
	decodeNumbers(t, data, &cases)
	states := map[string]map[string]any{}
	for _, c := range cases {
		key, _ := json.Marshal(c.State)
		states[string(key)] = c.State
	}
	// States the goldens lack: every bit set, and a null timeout's wait.
	states["every bit"] = map[string]any{"ok": true, "flags": json.Number("9223372036854775807")}
	copies, stateCopies := 0, 0
	sources := map[string]string{"fixture": mustFailScenario}
	for _, file := range files {
		src, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		sources[filepath.Base(file)] = string(src)
	}
	for name, src := range sources {
		sc, err := ParseScenario(src)
		if err != nil {
			t.Fatal(err)
		}
		vs, err := MustFailCopies(sc)
		if name == "ui_text.yaml" {
			// KNOWN-WRONG #2921: its backreference step cannot be read by Go's regexp, so the file has no copies yet.
			if err == nil || !strings.Contains(err.Error(), "cannot be read") {
				t.Errorf("%s: err = %v: when #2921 is fixed this exception goes", name, err)
			}
			continue
		}
		if err != nil {
			t.Errorf("%s: %v", name, err)
			continue
		}
		for _, v := range vs {
			copies++
			step := v.Scenario.Steps[v.Index]
			switch step.Kind {
			case KindWaitLog, KindExpectLog:
				p, _ := step.Spec["pattern"].(string)
				if _, err := regexp.Compile(substituteForCompile(p)); err != nil {
					t.Errorf("%s step %q: the copy's pattern /%s/ does not compile: %v", name, v.StepName, p, err)
				}
			case KindStateUntil:
				stateCopies++
				for _, state := range states {
					ok, _, err := stateMatches(state, step.Spec)
					if err != nil || ok {
						t.Errorf("%s step %q: a state satisfies the copy (ok=%v err=%v): %v", name, v.StepName, ok, err, state)
					}
				}
			}
		}
	}
	if copies == 0 || stateCopies == 0 {
		t.Fatalf("copies=%d state copies=%d", copies, stateCopies)
	}
}

func outcome(name, result, detail string) StepOutcome {
	return StepOutcome{Name: name, Result: result, Detail: detail}
}

func TestAnyRunThatIsNotRedAtTheChangedStepForItsValueDoesNotHold(t *testing.T) {
	const changed = 1
	pass := outcome("a", StepPass, "")
	for name, c := range map[string]struct {
		outcomes []StepOutcome
		held     bool
		why      string
	}{
		"red at the step, rest skipped": {[]StepOutcome{pass, outcome("b", StepFail, "no line matching /x/ within 2 s"), outcome("c", StepSkip, "")}, true, "no line matching"},
		"a state copy":                  {[]StepOutcome{pass, outcome("b", StepFail, "condition not met: party id=None"), outcome("c", StepSkip, "")}, true, "condition not met"},
		"the copy passed":               {[]StepOutcome{pass, outcome("b", StepPass, "x"), outcome("c", StepPass, "")}, false, "PASSED"},
		"red before the step":           {[]StepOutcome{outcome("a", StepFail, "boom"), outcome("b", StepSkip, "")}, false, "before the changed step"},
		"the game died":                 {[]StepOutcome{pass, outcome("b", StepFail, "the game exited before /x/; last state"), outcome("c", StepSkip, "")}, false, "another reason"},
		"a fatal line":                  {[]StepOutcome{pass, outcome("b", StepFail, "the game logged a fatal line before /x/: y"), outcome("c", StepSkip, "")}, false, "another reason"},
		"the endpoint failed":           {[]StepOutcome{pass, outcome("b", StepFail, "state failed: not ready"), outcome("c", StepSkip, "")}, false, "another reason"},
		"a later step ran":              {[]StepOutcome{pass, outcome("b", StepFail, "no line matching /x/ within 2 s"), outcome("c", StepPass, "")}, false, "ran after"},
		"the step was skipped":          {[]StepOutcome{pass, outcome("b", StepSkip, "")}, false, "skipped"},
		"another step":                  {[]StepOutcome{pass, outcome("z", StepFail, "no line matching /x/")}, false, `is "z"`},
		"too few outcomes":              {[]StepOutcome{pass}, false, "none for step"},
	} {
		v := JudgeMustFail(c.outcomes, changed, "b")
		if v.Held != c.held || !strings.Contains(v.Why, c.why) {
			t.Errorf("%s: %+v", name, v)
		}
	}
	if v := JudgeMustFail(nil, -1, "b"); v.Held {
		t.Errorf("a negative index holds: %+v", v)
	}
}

func TestACopiedPassValueIsRedAndTheOthersAreNotChanged(t *testing.T) {
	first := 1.0
	expects := handExpect(handHeight)
	expects = append(expects, harness.Expect{Name: "other", Query: expects[0].Query, Capture: "h", Want: &first})
	c, err := MustFailExpects(expects, 0)
	if err != nil {
		t.Fatal(err)
	}
	if *expects[0].Want != handHeight || *c[0].Want != MustFailWant || c[1].Want != &first {
		t.Errorf("want = %v, copy = %v, other = %v", *expects[0].Want, *c[0].Want, c[1].Want)
	}
	if _, err := MustFailExpects(expects, len(expects)); err == nil {
		t.Error("an index past the end was taken")
	}
	if _, err := MustFailExpects(expects, -1); err == nil {
		t.Error("a negative index was taken")
	}
}

func TestACopiedPassValueReadFromTheLogIsRedForTheValueAndNoOtherReason(t *testing.T) {
	window := windowOf(t, lineStart, lineHand, lineEnd)
	good := ReadPassRecord(1, window, handExpect(handHeight))
	if good.Failed() {
		t.Fatalf("the original pass is red: %+v", good)
	}
	copied, err := MustFailExpects(handExpect(handHeight), 0)
	if err != nil {
		t.Fatal(err)
	}
	got := ReadPassRecord(1, window, copied)
	if v := JudgePassMustFail(got, "hand"); !v.Held {
		t.Errorf("%+v %+v", v, got)
	}
}

func TestAPassCopyThatDoesNotHold(t *testing.T) {
	red := func(name string) harness.Check { return harness.Check{Name: name, OK: false} }
	ok := func(name string) harness.Check { return harness.Check{Name: name, OK: true} }
	for name, c := range map[string]struct {
		pass PassRecord
		why  string
	}{
		"unread":            {PassRecord{Index: 1, Error: "no record in the pass"}, "could not read"},
		"compared equal":    {PassRecord{Index: 1, Checks: []harness.Check{ok("v")}}, "does not compare"},
		"another value red": {PassRecord{Index: 1, Checks: []harness.Check{red("v"), red("w")}}, `"w", is red too`},
		"not read":          {PassRecord{Index: 1, Checks: []harness.Check{ok("w")}}, `no value named "v"`},
	} {
		if v := JudgePassMustFail(c.pass, "v"); v.Held || !strings.Contains(v.Why, c.why) {
			t.Errorf("%s: %+v", name, v)
		}
	}
}

func TestTheVerdictIsKeptInTheRunRecord(t *testing.T) {
	work := t.TempDir()
	rec, err := OpenRecord(work)
	if err != nil {
		t.Fatal(err)
	}
	held := MustFailVerdict{Held: true, Index: heldIndex, StepName: "line", Why: "no line matching /x/"}
	not := MustFailVerdict{Index: notHeldIndex, StepName: "state", Why: "the copy PASSED"}
	if err := RecordMustFail(rec, "invite", held); err != nil {
		t.Fatal(err)
	}
	if err := RecordMustFail(rec, "invite", not); err != nil {
		t.Fatal(err)
	}
	if err := rec.Close(); err != nil {
		t.Fatal(err)
	}
	records := readRecords(t, RecordPath(work))
	if len(records) != twoEvents {
		t.Fatalf("%d records", len(records))
	}
	if r := records[0]; r["event"] != "must_fail" || r["level"] != "info" || r["scenario"] != "invite" || r["step"] != "line" ||
		r["held"] != true || r["index"] != float64(heldIndex) || r["why"] != held.Why {
		t.Errorf("%v", r)
	}
	if r := records[1]; r["level"] != "warn" || r["held"] != false || r["step"] != "state" {
		t.Errorf("%v", r)
	}
}

func TestARecordThatCannotBeWrittenIsAnErrorOfTheVerdict(t *testing.T) {
	work := t.TempDir()
	rec, err := OpenRecord(work)
	if err != nil {
		t.Fatal(err)
	}
	if err := rec.Close(); err != nil {
		t.Fatal(err)
	}
	if err := RecordMustFail(rec, "invite", MustFailVerdict{Held: true}); err == nil {
		t.Error("a write after the record was closed reported no error")
	}
}

func TestAWaitWhoseTimeoutIsNullIsGivenOneToo(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: w\n    wait_log: {pattern: x, timeout: null}\n")
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, 0, ModeAllLiterals)
	if err != nil {
		t.Fatal(err)
	}
	if got := c.Steps[0].Spec["timeout"]; got != int64(mustFailWait.Seconds()) {
		t.Errorf("timeout = %#v", got)
	}
}

func TestAPartyJoiningCopyReadsTheJoiningField(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    state_until: {party_joining: false, party_room: 7}\n")
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, 0, ModeValue)
	if err != nil {
		t.Fatal(err)
	}
	if spec := c.Steps[0].Spec; spec["path"] != "party.joining" || spec["equals"] != mustFailText || spec["party_room"] != nil {
		t.Errorf("%#v", spec)
	}
}

// copyOutcome runs a one-step scenario with a log pattern, in the given mode, on a console that holds "ready 3", and judges it.
func copyOutcome(t *testing.T, kind, pattern, mode string) MustFailVerdict {
	t.Helper()
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    " + kind + ": {pattern: '" + pattern + "', timeout: 1}\n")
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, 0, mode)
	if err != nil {
		t.Fatal(err)
	}
	f := newFakeEnv("ready 3\n")
	out, _ := RunSteps(c, f.env())
	return JudgeMustFail(out, 0, "s")
}

func TestACopyOfAPatternThatTakesItsValueOptionallyOrNotAtAllPasses(t *testing.T) {
	for name, c := range map[string]struct {
		pattern, mode string
	}{
		"an optional value": {`ready( 3)?`, ModeLastLiteral},
		"an optional whole": {`(ready 3)?`, ModeAllLiterals},
		"an optional word":  {`(?:ready 3)*`, ModeAllLiterals},
	} {
		v := copyOutcome(t, KindExpectLog, c.pattern, c.mode)
		if v.Held || !strings.Contains(v.Why, "PASSED") {
			t.Errorf("%s: %+v", name, v)
		}
	}
}

func TestACopyOfAPatternThatNeedsItsValueIsRed(t *testing.T) {
	for _, mode := range []string{ModeAllLiterals, ModeLastLiteral} {
		if v := copyOutcome(t, KindExpectLog, `ready 3`, mode); !v.Held {
			t.Errorf("%s: %+v", mode, v)
		}
	}
	// A pattern with no literal text has no expected value to change: its copy only proves a line that cannot match is red.
	for _, pattern := range []string{`\d+`, `.*`, `\d+|\w+`} {
		if v := copyOutcome(t, KindExpectLog, pattern, ModeTail); !v.Held {
			t.Errorf("tail of /%s/: %+v", pattern, v)
		}
	}
}

func TestTheCopiesOfAPatternFollowItsLiteralsAndAlternations(t *testing.T) {
	for pattern, want := range map[string][]string{
		`ready 3`:           {ModeAllLiterals},
		`(?:joined|left) x`: {ModeAllLiterals, ModeLastLiteral},
		`(?:joined|left)`:   {ModeAllLiterals},
		`\d+`:               {ModeTail},
		`a\d+b`:             {ModeAllLiterals, ModeLastLiteral},
	} {
		got, err := modesOf(Step{Kind: KindExpectLog, Spec: map[string]any{"pattern": pattern}})
		if err != nil || !reflect.DeepEqual(got, want) {
			t.Errorf("/%s/: %v, %v; want %v", pattern, got, err, want)
		}
	}
	if _, err := modesOf(Step{Kind: KindExpectLog, Spec: map[string]any{"pattern": backrefPattern}}); err == nil || !strings.Contains(err.Error(), "cannot be read") {
		t.Errorf("the backreference pattern: %v", err)
	}
}

func TestOnlyTheLastLiteralOutsideAnAlternationIsChanged(t *testing.T) {
	got, err := replaceLiterals(`aa\d+bb`, ModeLastLiteral)
	if err != nil || !strings.Contains(got, "aa") || strings.Contains(got, "bb") {
		t.Errorf("%q, %v", got, err)
	}
	got, err = replaceLiterals(`aa\d+bb`, ModeAllLiterals)
	if err != nil || strings.Contains(got, "aa") || strings.Contains(got, "bb") {
		t.Errorf("%q, %v", got, err)
	}
	if _, err := replaceLiterals(`\d+`, ModeAllLiterals); err == nil {
		t.Error("a pattern with no literal text has an all-literals copy")
	}
}

func TestAStateCopyThatTimedOutBeforeReadingAnyStateDoesNotHold(t *testing.T) {
	out := []StepOutcome{outcome("s", StepFail, "condition not met: ; last state: none logged; last warnings/errors: none")}
	if v := JudgeMustFail(out, 0, "s"); v.Held || !strings.Contains(v.Why, "before it read any state") {
		t.Errorf("%+v", v)
	}
}

func TestALogStepHasNoValueCopyAndAStateStepNoLogCopy(t *testing.T) {
	sc := parseMustFail(t)
	if _, err := MustFailScenario(sc, waitIndex, ModeValue); err == nil {
		t.Error("a log step has a value copy")
	}
	if _, err := MustFailScenario(sc, firstStateIndex, ModeAllLiterals); err == nil {
		t.Error("a state step has a log copy")
	}
}

func TestTheLastLiteralCopyKeepsTheAlternationsAndChangesTheOneBeforeThem(t *testing.T) {
	got, err := replaceLiterals(`xx(?:aa|bb)`, ModeLastLiteral)
	if err != nil || strings.Contains(got, "xx") || !strings.Contains(got, "aa") || !strings.Contains(got, "bb") {
		t.Errorf("%q, %v", got, err)
	}
}

func TestAnExpectCopyWithNoTimeoutGetsNone(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    expect_log: {pattern: x}\n")
	if err != nil {
		t.Fatal(err)
	}
	c, err := MustFailScenario(sc, 0, ModeAllLiterals)
	if err != nil {
		t.Fatal(err)
	}
	if _, has := c.Steps[0].Spec["timeout"]; has {
		t.Errorf("%#v", c.Steps[0].Spec)
	}
}

func TestTheStandInCharacterIsOneNoLogLineHolds(t *testing.T) {
	if impossibleRune <= unicode.MaxASCII || !unicode.Is(unicode.Co, impossibleRune) {
		t.Errorf("%U is not a private-use character beyond ASCII", impossibleRune)
	}
}

func TestAnOptionalLiteralByDesignIsFlaggedAndAnAlternationOfTheTwoLinesIsNot(t *testing.T) {
	// ui_text.yaml's `set_text=ok(_detoured)?`: the copy passes on the correct line, so the verdict is not held until the scenario
	// says the two lines as an alternation.
	f := func(pattern string) MustFailVerdict {
		sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    expect_log: {pattern: '" + pattern + "', timeout: 1}\n")
		if err != nil {
			t.Fatal(err)
		}
		c, err := MustFailScenario(sc, 0, ModeLastLiteral)
		if err != nil {
			t.Fatal(err)
		}
		out, _ := RunSteps(c, newFakeEnv("set_text=ok\n").env())
		return JudgeMustFail(out, 0, "s")
	}
	if v := f(`set_text=ok(_detoured)?`); v.Held {
		t.Errorf("an optional literal held: %+v", v)
	}
	if v := f(`set_text=(?:ok|ok_detoured)`); !v.Held {
		t.Errorf("an alternation of the two lines did not hold: %+v", v)
	}
}

func TestAPatternWithOneLiteralHasOneLogCopy(t *testing.T) {
	sc, err := ParseScenario("name: t\nsteps:\n  - name: s\n    expect_log: {pattern: 'profile update succeeded'}\n")
	if err != nil {
		t.Fatal(err)
	}
	vs, err := MustFailCopies(sc)
	if err != nil || len(vs) != 1 || vs[0].Mode != ModeAllLiterals {
		t.Errorf("%+v, %v", vs, err)
	}
}
