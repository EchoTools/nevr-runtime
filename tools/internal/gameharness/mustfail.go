package gameharness

import (
	"context"
	"encoding/json"
	"fmt"
	"log/slog"
	"math"
	"regexp/syntax"
	"sort"
	"strings"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

// The must-fail check (ADR 0052 decision 5): before a scenario is trusted for a feature, a copy of it with one expected value that no
// correct run can produce is run the same way, and must come back red on that step, naming it; the red result is kept in the
// record. A copy that passes means the pattern or the read is wrong, and the scenario is fixed before it is used.
//
// This file makes the copies and judges their outcomes. It runs nothing: the copy goes through the same RunSteps (or the same
// pass read) as the scenario, with a real game or a fake one.

const (
	// mustFailText is the value a copy expects in place of a text: no log line holds it, no state field is it.
	mustFailText = "must-fail: a value no correct run can produce"
	// mustFailCount is the count a copy expects in place of a count: a length or a number of items is never negative.
	mustFailCount = int64(-1)
	// mustFailBit is a bit mask a copy asks to be both set and clear, which no integer can satisfy.
	mustFailBit = int64(1) << mustFailBitShift
	// mustFailBitShift is the position of that bit; it is below the sign bit, so the mask is an int64 a YAML integer holds.
	mustFailBitShift = 40
	// mustFailWait is how long a wait_log copy waits: the original may wait with no timeout for as long as the game runs, and a copy
	// that cannot match must end.
	mustFailWait = 5 * time.Second
	// MustFailWant is the Want of a copied pass value: no log value is the largest finite float.
	MustFailWant = math.MaxFloat64
	// impossibleTail matches no text at all (a character that is neither a space nor not a space).
	impossibleTail = `[^\s\S]`
	// impossibleRune stands in for each character of a literal a copy changes: a private-use character no log line holds.
	impossibleRune = '\uE000'
)

// The ways a copy changes its step's expected value.
const (
	// ModeValue is a state_until check made unsatisfiable: its expected value is the sentinel.
	ModeValue = "value"
	// ModeAllLiterals replaces every literal text of a log pattern. A pattern that still matches is vacuous (".*", an optional whole).
	ModeAllLiterals = "all-literals"
	// ModeLastLiteral replaces the last literal text of a log pattern that is not inside an alternation: the expected value at the end
	// of the line. A pattern that still matches took that literal optionally (`ready( 3)?`): the copy passes and the verdict says the
	// pattern accepts a line without its value. A literal that is optional by design (`ok(_detoured)?`) is flagged the same way; the
	// scenario is fixed by writing the two lines as a group (`set_text=(?:ok|ok_detoured)`): Go factors the shared `ok` out of the alternation, so the copy changes that literal and is red on a correct line. A value matched by
	// a class (`\d+`) or an alternation is not tested: the pattern holds no expected value there to change.
	ModeLastLiteral = "last-literal"
	// ModeTail is for a pattern with no literal text (`\d+`): a tail that matches nothing is added.
	ModeTail = "tail"
)

// MustFailVariant is one copy of a scenario: the step whose expected value was made impossible and the copy to run.
type MustFailVariant struct {
	Index    int
	StepName string
	// Mode is how the value was changed (ModeValue, ModeAllLiterals, ModeLastLiteral, ModeTail). Each variant of a step must hold.
	Mode     string
	Scenario Scenario
}

// hasExpectation reports whether a step has an expected value a copy can change: a pattern to find or a state to hold. An inject,
// a fire or an op expects nothing of the game, so it has no copy.
func hasExpectation(s Step) bool {
	switch s.Kind {
	case KindWaitLog, KindExpectLog, KindStateUntil:
		return true
	}
	return false
}

// MustFailCopies returns the copies of the scenario in step order: one for each state_until step, and for each log step the copies
// its pattern allows (the all-literals copy and, where it has one, the last-literal copy; a pattern with no literal text gets the
// tail copy). Each of a step's copies must come back red.
func MustFailCopies(sc Scenario) ([]MustFailVariant, error) {
	var out []MustFailVariant
	for i, s := range sc.Steps {
		if !hasExpectation(s) {
			continue
		}
		modes, err := modesOf(s)
		if err != nil {
			return nil, fmt.Errorf("step %d %q: %w", i, s.Name, err)
		}
		for _, m := range modes {
			c, err := MustFailScenario(sc, i, m)
			if err != nil {
				return nil, err
			}
			out = append(out, MustFailVariant{Index: i, StepName: s.Name, Mode: m, Scenario: c})
		}
	}
	return out, nil
}

// modesOf lists the ways a step's expected value can be changed.
func modesOf(s Step) ([]string, error) {
	if s.Kind == KindStateUntil {
		return []string{ModeValue}, nil
	}
	p, ok := s.Spec["pattern"].(string)
	if !ok {
		return nil, fmt.Errorf("the step has no text pattern to change")
	}
	lits, err := literalsOf(p)
	if err != nil {
		return nil, err
	}
	if len(lits) == 0 {
		return []string{ModeTail}, nil
	}
	modes := []string{ModeAllLiterals}
	for _, l := range lits {
		if l.inAlternation {
			continue
		}
		// A pattern with one literal and nothing else to change has one copy: both modes would write the same pattern.
		all, err := replaceLiterals(p, ModeAllLiterals)
		if err != nil {
			return nil, err
		}
		last, err := replaceLiterals(p, ModeLastLiteral)
		if err != nil {
			return nil, err
		}
		if all != last {
			modes = append(modes, ModeLastLiteral)
		}
		break
	}
	return modes, nil
}

// literal is one literal text of a parsed pattern.
type literal struct {
	node          *syntax.Regexp
	inAlternation bool
}

// literalsOf parses the pattern and lists its literal texts in order.
func literalsOf(pattern string) ([]literal, error) {
	re, err := syntax.Parse(pattern, syntax.Perl)
	if err != nil {
		return nil, fmt.Errorf("the pattern /%s/ cannot be read: %v", pattern, err)
	}
	var out []literal
	var walk func(n *syntax.Regexp, alt bool)
	walk = func(n *syntax.Regexp, alt bool) {
		if n.Op == syntax.OpLiteral {
			out = append(out, literal{node: n, inAlternation: alt})
		}
		for _, sub := range n.Sub {
			walk(sub, alt || n.Op == syntax.OpAlternate)
		}
	}
	walk(re, false)
	return out, nil
}

// replaceLiterals writes the pattern with the chosen literals' characters replaced by impossibleRune; it returns the text of the
// parsed pattern, which means the same as the original does.
func replaceLiterals(pattern, mode string) (string, error) {
	re, err := syntax.Parse(pattern, syntax.Perl)
	if err != nil {
		return "", fmt.Errorf("the pattern /%s/ cannot be read: %v", pattern, err)
	}
	var lits []*syntax.Regexp
	var walk func(n *syntax.Regexp, alt bool)
	walk = func(n *syntax.Regexp, alt bool) {
		if n.Op == syntax.OpLiteral {
			if mode == ModeAllLiterals || !alt {
				lits = append(lits, n)
			}
		}
		for _, sub := range n.Sub {
			walk(sub, alt || n.Op == syntax.OpAlternate)
		}
	}
	walk(re, false)
	if len(lits) == 0 {
		return "", fmt.Errorf("the pattern /%s/ has no literal text for the %s copy", pattern, mode)
	}
	if mode == ModeLastLiteral {
		lits = lits[len(lits)-1:]
	}
	for _, n := range lits {
		for i := range n.Rune {
			n.Rune[i] = impossibleRune
		}
	}
	return re.String(), nil
}

// MustFailScenario copies the scenario with the expected value of step index made one that no correct run can produce, in the way mode
// says (ModeValue for a state_until step; ModeAllLiterals, ModeLastLiteral or ModeTail for a log step). Nothing else changes, so the
// copy runs as the scenario does up to that step. The scenario given is not changed.
func MustFailScenario(sc Scenario, index int, mode string) (Scenario, error) {
	if index < 0 || index >= len(sc.Steps) {
		return Scenario{}, fmt.Errorf("the scenario has no step %d (it has %d)", index, len(sc.Steps))
	}
	step := sc.Steps[index]
	if !hasExpectation(step) {
		return Scenario{}, fmt.Errorf("step %d %q is a %s: it expects nothing of the game, so there is no value to make impossible", index, step.Name, step.Kind)
	}
	spec := copyMap(step.Spec)
	switch step.Kind {
	case KindWaitLog, KindExpectLog:
		if err := impossiblePattern(spec, mode); err != nil {
			return Scenario{}, fmt.Errorf("step %d %q: %w", index, step.Name, err)
		}
		if _, has := spec["timeout"]; step.Kind == KindWaitLog && (!has || spec["timeout"] == nil) {
			spec["timeout"] = int64(mustFailWait / time.Second)
		}
	case KindStateUntil:
		if mode != ModeValue {
			return Scenario{}, fmt.Errorf("step %d %q: a state_until step has the %s copy only", index, step.Name, ModeValue)
		}
		changed, err := impossibleState(spec)
		if err != nil {
			return Scenario{}, fmt.Errorf("step %d %q: %w", index, step.Name, err)
		}
		spec = changed
	}
	out := Scenario{Name: sc.Name, Description: sc.Description, Vars: copyMap(sc.Vars), Steps: make([]Step, len(sc.Steps))}
	copy(out.Steps, sc.Steps)
	step.Spec = spec
	out.Steps[index] = step
	return out, nil
}

// impossiblePattern changes the step's pattern as mode says.
func impossiblePattern(spec map[string]any, mode string) error {
	p, ok := spec["pattern"].(string)
	if !ok {
		return fmt.Errorf("the step has no text pattern to change")
	}
	switch mode {
	case ModeTail:
		spec["pattern"] = "(?:" + p + ")" + impossibleTail
	case ModeAllLiterals, ModeLastLiteral:
		changed, err := replaceLiterals(p, mode)
		if err != nil {
			return err
		}
		spec["pattern"] = changed
	default:
		return fmt.Errorf("a log step has no %q copy", mode)
	}
	return nil
}

// stateChecks are the check keys of a state_until step in the order stateMatches reads them: the first one present is the check.
var stateChecks = []string{specPartyJoinable, specPath, specPartyMembers, specPartyJoining, specFriend, specFriendInvitable, specInviteCount}

// kept are the keys of a state_until spec that are not part of its check and stay in the copy.
var kept = []string{"timeout", "save"}

// impossibleState rewrites the check of a state_until spec into one no state can satisfy.
func impossibleState(spec map[string]any) (map[string]any, error) {
	check := ""
	for _, k := range stateChecks {
		if _, ok := spec[k]; ok {
			check = k
			break
		}
	}
	if check == "" {
		keys := make([]string, 0, len(spec))
		for k := range spec {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		return nil, fmt.Errorf("the step's check is not one the runner knows (%s), so no value can be made impossible", strings.Join(keys, ", "))
	}
	out := map[string]any{}
	for _, k := range kept {
		if v, ok := spec[k]; ok {
			out[k] = v
		}
	}
	switch check {
	case specPartyJoinable:
		out[specPath], out["equals"] = "party.joinable", mustFailText
	case specPartyJoining:
		out[specPath], out["equals"] = "party.joining", mustFailText
	case specPath:
		out[specPath] = spec[specPath]
		_, hasIn := spec["contains"]
		_, hasOut := spec["lacks"]
		_, hasSet := spec["bits_set"]
		_, hasClear := spec["bits_clear"]
		switch {
		case hasIn || hasOut:
			out["contains"] = mustFailText
		case hasSet || hasClear:
			out["bits_set"], out["bits_clear"] = mustFailBit, mustFailBit
		default:
			out["equals"] = mustFailText
		}
	case specPartyMembers:
		out[specPartyMembers] = mustFailCount
	case specInviteCount:
		out[specInviteCount] = mustFailCount
	case specFriend:
		fields, ok := spec[specFriend].(map[string]any)
		if !ok {
			return nil, fmt.Errorf("friend needs a mapping with an id")
		}
		changed := copyMap(fields)
		changed["must_fail"] = mustFailText
		out[specFriend] = changed
	case specFriendInvitable:
		out[specFriend] = map[string]any{"id": spec[specFriendInvitable], "invitable": mustFailText}
	}
	return out, nil
}

// copyMap copies a mapping and the mappings and lists inside it.
func copyMap(m map[string]any) map[string]any {
	if m == nil {
		return nil
	}
	out := make(map[string]any, len(m))
	for k, v := range m {
		out[k] = copyValue(v)
	}
	return out
}

func copyValue(v any) any {
	switch t := v.(type) {
	case map[string]any:
		return copyMap(t)
	case []any:
		out := make([]any, len(t))
		for i, e := range t {
			out[i] = copyValue(e)
		}
		return out
	}
	return v
}

// MustFailVerdict is what a copy's run says about its scenario.
type MustFailVerdict struct {
	// Held is true when the copy came back red on the changed step, for the changed value: the scenario's pattern or read is
	// sensitive to that value.
	Held     bool   `json:"held"`
	Index    int    `json:"index"`
	StepName string `json:"step"`
	// Why says what the copy did when it did not hold, or the step's own failure text when it did.
	Why string `json:"why"`
}

// What a red step says when it failed because its expected value was not found, as opposed to the game dying, the host stopping
// it or the endpoint failing: only the first is a must-fail result.
const (
	notFoundPattern = "no line matching /"
	notFoundState   = "condition not met: "
)

// JudgeMustFail reads the outcomes of a copy's run. The copy holds when the changed step is FAIL for the value not being found, every
// step before it PASS and every step after it SKIP. A copy that passes the step means the pattern or the read is wrong; one that
// fails earlier, fails for another reason (the game died, an endpoint refused), or fails a step other than the changed one proves
// nothing about the changed step.
func JudgeMustFail(outcomes []StepOutcome, index int, stepName string) MustFailVerdict {
	v := MustFailVerdict{Index: index, StepName: stepName}
	if index < 0 || index >= len(outcomes) {
		v.Why = fmt.Sprintf("the run has %d outcomes, none for step %d", len(outcomes), index)
		return v
	}
	for i := 0; i < index; i++ {
		if outcomes[i].Result != StepPass {
			v.Why = fmt.Sprintf("the copy %s step %d %q before the changed step: %s", failedWord(outcomes[i].Result), i, outcomes[i].Name, outcomes[i].Detail)
			return v
		}
	}
	got := outcomes[index]
	if got.Name != stepName {
		v.Why = fmt.Sprintf("step %d is %q, not %q", index, got.Name, stepName)
		return v
	}
	switch got.Result {
	case StepPass:
		v.Why = "the copy PASSED the changed step: its pattern or its read is wrong, and the scenario is fixed before it is used"
		return v
	case StepSkip:
		v.Why = "the changed step was skipped"
		return v
	}
	if !strings.HasPrefix(got.Detail, notFoundPattern) && !strings.HasPrefix(got.Detail, notFoundState) {
		v.Why = "the copy failed the changed step for another reason than the value not being found: " + got.Detail
		return v
	}
	if strings.HasPrefix(got.Detail, notFoundState+"; ") {
		v.Why = "the step timed out before it read any state, so its value was not tested: " + got.Detail
		return v
	}
	for i := index + 1; i < len(outcomes); i++ {
		if outcomes[i].Result != StepSkip {
			v.Why = fmt.Sprintf("step %d %q ran after the red step", i, outcomes[i].Name)
			return v
		}
	}
	v.Held, v.Why = true, got.Detail
	return v
}

func failedWord(result string) string {
	if result == StepFail {
		return "failed"
	}
	return "did not pass"
}

// MustFailExpects copies a pass's expected values with the Want of the one at index made impossible. The others are not changed.
func MustFailExpects(expects []harness.Expect, index int) ([]harness.Expect, error) {
	if index < 0 || index >= len(expects) {
		return nil, fmt.Errorf("the pass has no expected value %d (it has %d)", index, len(expects))
	}
	out := make([]harness.Expect, len(expects))
	copy(out, expects)
	w := float64(MustFailWant)
	out[index].Want = &w
	return out, nil
}

// JudgePassMustFail reads the copy of a pass: it holds when the value was read (the pass has no error) and exactly the changed value
// is red. A pass that could not read its values proves nothing about the changed one; a changed value that matched its impossible
// Want cannot happen and is reported as a defect.
func JudgePassMustFail(p PassRecord, name string) MustFailVerdict {
	v := MustFailVerdict{Index: p.Index, StepName: name}
	if p.Error != "" {
		v.Why = "the pass could not read its values, so the changed value was not tested: " + p.Error
		return v
	}
	found := false
	for _, c := range p.Checks {
		switch {
		case c.Name == name && c.OK:
			v.Why = "the changed value matched an impossible Want: the check does not compare"
			return v
		case c.Name == name:
			found = true
		case !c.OK:
			v.Why = fmt.Sprintf("another value, %q, is red too", c.Name)
			return v
		}
	}
	if !found {
		v.Why = fmt.Sprintf("the pass read no value named %q", name)
		return v
	}
	v.Held, v.Why = true, "the changed value read, and was red as it must be"
	return v
}

// mustFailRecordEvent is the event of a must-fail record in the run record.
const mustFailRecordEvent = "must_fail"

// RecordMustFail writes the verdict of a copy into the run record: the red result is kept there (ADR 0052 decision 5). A verdict that
// did not hold is written at warn. It returns the record's write error.
func RecordMustFail(l *runlog.Log, scenario string, v MustFailVerdict) error {
	level := slog.LevelInfo
	if !v.Held {
		level = slog.LevelWarn
	}
	body, err := json.Marshal(v)
	if err != nil {
		return err
	}
	l.Logger.Log(context.Background(), level, mustFailRecordEvent, "scenario", scenario, "step", v.StepName, "index", v.Index, "held", v.Held, "why", v.Why, "verdict", string(body))
	return l.Err()
}
