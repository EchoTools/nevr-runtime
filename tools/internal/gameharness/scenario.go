package gameharness

import (
	"encoding/json"
	"fmt"
	"regexp"
	"strconv"
	"strings"
)

// The step kinds of a scenario file (tools/scenario/run_scenario.py STEP_KINDS): the Python runner's format, kept so the social
// scenarios run unchanged on this runner (ADR 0052 decision 1).
const (
	KindWaitLog    = "wait_log"
	KindExpectLog  = "expect_log"
	KindStateUntil = "state_until"
	KindInject     = "inject"
	KindFire       = "fire"
	// KindOp sends one named control op with its fields (#2875, the B1 harness): the Python runner has no such kind.
	KindOp = "op"
)

// StepKinds is every kind a step may have, in the runner's order.
var StepKinds = []string{KindWaitLog, KindExpectLog, KindStateUntil, KindInject, KindFire, KindOp}

// unsupportedTop are the top-level keys the Python runner refuses: scenarios run against the production login.
var unsupportedTop = []string{"server", "peers", "friends", "met"}

// JoinInvite is the one value a scenario's `join` key may take: the client joins its party through an invite code before the
// scenario's own steps, in place of the game's matchmaking (-mp). The Python runner (tools/scenario/run_scenario.py) does not read
// `join` at all.
const JoinInvite = "invite"

// escapeWidth is the length of `$$`.
const escapeWidth = len("$$")

// Step is one step of a scenario: its name, its kind and the mapping under the kind's key.
type Step struct {
	Name string
	Kind string
	// Spec is the mapping under the kind key, for example {pattern: ..., timeout: 5} of a wait_log.
	Spec map[string]any
	// Save is a fire step's `save`: reply field names by variable name.
	Save map[string]any
	// Diagnose is an expect_log step's patterns to look for in the log when the expected one is missing.
	Diagnose []string
	// BudgetTimeout is set on a waiting step whose timeout is the run's wait budget (applyWaitBudget gives it), not one the step
	// names: a timeout's classification says which of the two ended the wait.
	BudgetTimeout bool
}

// Scenario is a loaded scenario file.
type Scenario struct {
	Name        string
	Description string
	Vars        map[string]any
	Steps       []Step
	// Join is the `join` key: JoinInvite, or empty when the scenario declares none.
	Join string
}

var (
	wholeVariable = regexp.MustCompile(`^\$\{([A-Za-z0-9_]+)\}$`)
	identStart    = regexp.MustCompile(`^[A-Za-z_]$`)
	identPart     = regexp.MustCompile(`^[A-Za-z0-9_]$`)
)

// ParseScenario reads a scenario file's text. Each step has its ${name} variables from the file's `vars` put in, as the Python
// runner does at load; a name the file does not define stays for the run, where a step's `save` may give it.
func ParseScenario(src string) (Scenario, error) {
	tree, err := ParseYAML(src)
	if err != nil {
		return Scenario{}, err
	}
	data, ok := tree.(map[string]any)
	if !ok {
		return Scenario{}, fmt.Errorf("a scenario is a mapping with `name` and `steps`")
	}
	name, nameOK := data["name"].(string)
	rawSteps, stepsOK := data["steps"].([]any)
	if !nameOK || !stepsOK {
		return Scenario{}, fmt.Errorf("a scenario needs `name` (text) and `steps` (a list)")
	}
	sc := Scenario{Name: name, Vars: map[string]any{}}
	sc.Description, _ = data["description"].(string)
	if j, has := data["join"]; has {
		if j != JoinInvite {
			return Scenario{}, fmt.Errorf("`join` must be %q, the only join this runner makes; got %s", JoinInvite, pyRepr(j))
		}
		sc.Join = JoinInvite
	}
	if v, has := data["vars"]; has && v != nil {
		vars, isMap := v.(map[string]any)
		if !isMap {
			return Scenario{}, fmt.Errorf("`vars` is a mapping")
		}
		sc.Vars = vars
	}
	for i, raw := range rawSteps {
		m, isMap := raw.(map[string]any)
		if !isMap {
			return Scenario{}, fmt.Errorf("step %d is not a mapping", i+1)
		}
		var kinds []string
		for _, k := range StepKinds {
			if _, has := m[k]; has {
				kinds = append(kinds, k)
			}
		}
		stepName, named := m["name"].(string)
		if !named || len(kinds) != 1 {
			return Scenario{}, fmt.Errorf("step %d needs a name and exactly one of %s", i+1, strings.Join(StepKinds, ", "))
		}
		sub, _ := Substitute(m, sc.Vars).(map[string]any)
		spec, isSpec := sub[kinds[0]].(map[string]any)
		if !isSpec {
			return Scenario{}, fmt.Errorf("step %d (%s): %s takes a mapping", i+1, stepName, kinds[0])
		}
		st := Step{Name: stepName, Kind: kinds[0], Spec: spec}
		if s, has := sub["save"]; has && s != nil {
			save, isMap := s.(map[string]any)
			if !isMap {
				return Scenario{}, fmt.Errorf("step %d (%s): save is a mapping", i+1, stepName)
			}
			st.Save = save
		}
		if d, has := sub["diagnose"]; has && d != nil {
			list, isList := d.([]any)
			if !isList {
				return Scenario{}, fmt.Errorf("step %d (%s): diagnose is a list of patterns", i+1, stepName)
			}
			for _, p := range list {
				text, isText := p.(string)
				if !isText {
					return Scenario{}, fmt.Errorf("step %d (%s): diagnose holds only patterns", i+1, stepName)
				}
				st.Diagnose = append(st.Diagnose, text)
			}
		}
		sc.Steps = append(sc.Steps, st)
	}
	var unsupported []string
	for _, k := range unsupportedTop {
		if _, has := data[k]; has {
			unsupported = append(unsupported, k)
		}
	}
	if len(unsupported) > 0 {
		return Scenario{}, fmt.Errorf("%s not supported: scenarios run against the production login", strings.Join(unsupported, ", "))
	}
	return sc, nil
}

// Substitute expands ${name} and $name in the strings of v (maps and lists too), as Python's string.Template.safe_substitute
// does; a string that is exactly one ${name} keeps the variable's type, so `id: ${friend_id}` stays an integer. A name the
// variables lack stays as written; `$$` becomes `$`. A variable that is a list or a mapping cannot go inside a
// string here (Python would print its repr, with the keys in the order they were added): that is left as written too. A number from
// a saved reply and a null are written as Python's str() writes them.
func Substitute(v any, vars map[string]any) any {
	switch t := v.(type) {
	case string:
		if m := wholeVariable.FindStringSubmatch(t); m != nil {
			if val, has := vars[m[1]]; has {
				return val
			}
		}
		return substituteString(t, vars)
	case map[string]any:
		out := make(map[string]any, len(t))
		for k, x := range t {
			out[k] = Substitute(x, vars)
		}
		return out
	case []any:
		out := make([]any, len(t))
		for i, x := range t {
			out[i] = Substitute(x, vars)
		}
		return out
	}
	return v
}

// substituteString is string.Template.safe_substitute over one string.
func substituteString(s string, vars map[string]any) string {
	var b strings.Builder
	for i := 0; i < len(s); {
		if s[i] != '$' {
			b.WriteByte(s[i])
			i++
			continue
		}
		if i+1 < len(s) && s[i+1] == '$' {
			b.WriteByte('$')
			i += escapeWidth
			continue
		}
		name, end := placeholder(s, i)
		if name == "" {
			b.WriteByte('$')
			i++
			continue
		}
		val, has := vars[name]
		if text, ok := inText(val); has && ok {
			b.WriteString(text)
		} else {
			b.WriteString(s[i:end])
		}
		i = end
	}
	return b.String()
}

// placeholder reads `$name` or `${name}` at s[at]; name is empty when it is neither.
func placeholder(s string, at int) (name string, end int) {
	j := at + 1
	if j < len(s) && s[j] == '{' {
		k := j + 1
		start := k
		for k < len(s) && identPart.MatchString(string(s[k])) {
			k++
		}
		if k > start && k < len(s) && s[k] == '}' && identStart.MatchString(string(s[start])) {
			return s[start:k], k + 1
		}
		return "", at
	}
	start := j
	if start >= len(s) || !identStart.MatchString(string(s[start])) {
		return "", at
	}
	for j < len(s) && identPart.MatchString(string(s[j])) {
		j++
	}
	return s[start:j], j
}

// inText is how Python's str() writes the value into a string, for the kinds a scenario holds.
func inText(v any) (string, bool) {
	switch t := v.(type) {
	case string:
		return t, true
	case int64:
		return strconv.FormatInt(t, decimal), true
	case bool:
		if t {
			return "True", true
		}
		return "False", true
	case float64, json.Number, nil:
		// A reply field a fire step saved (the control endpoint's JSON, read with UseNumber), or a float in the file.
		return pyStr(t), true
	}
	return "", false
}
