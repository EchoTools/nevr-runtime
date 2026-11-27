package gameharness

import (
	"bytes"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strconv"
	"strings"
	"testing"
)

// The scenario files of the repository and their goldens: testdata/scenarios/<name>.json is what PyYAML 6.0.3's yaml.safe_load
// returned for tools/scenario/scenarios/<name>.yaml, written by json.dumps(sort_keys=True).
const (
	minProbes      = 1000
	halfDivisor    = 2
	bigNumber      = 1000000000000000001
	halfPlus       = 1.5
	pointFive      = 0.5
	fifteenHundred = 1500
	answer         = 42
	five           = 5
	seven          = 7
	three          = 3
	threeSteps     = 3
	fireStep       = 2
)

const (
	scenarioDir = "../../scenario/scenarios"
	goldenDir   = "testdata/scenarios"
)

func canonical(t *testing.T, v any) string {
	t.Helper()
	b, err := json.Marshal(v)
	if err != nil {
		t.Fatal(err)
	}
	var back any
	dec := json.NewDecoder(bytes.NewReader(b))
	dec.UseNumber()
	if err := dec.Decode(&back); err != nil {
		t.Fatal(err)
	}
	out, err := json.Marshal(back)
	if err != nil {
		t.Fatal(err)
	}
	return string(out)
}

func TestEveryScenarioFileParsesToWhatPyYAMLReturnedForIt(t *testing.T) {
	files, err := filepath.Glob(filepath.Join(scenarioDir, "*.yaml"))
	if err != nil || len(files) == 0 {
		t.Fatalf("no scenario files under %s: %v", scenarioDir, err)
	}
	withGolden := 0
	for _, f := range files {
		src, err := os.ReadFile(f)
		if err != nil {
			t.Fatal(err)
		}
		got, err := ParseYAML(string(src))
		if err != nil {
			t.Errorf("%s: %v", f, err)
			continue
		}
		if _, err := ParseScenario(string(src)); err != nil {
			t.Errorf("%s as a scenario: %v", f, err)
		}
		golden, err := os.ReadFile(filepath.Join(goldenDir, strings.TrimSuffix(filepath.Base(f), ".yaml")+".json"))
		if os.IsNotExist(err) {
			continue // a scenario added after the goldens is parsed and validated, and has no PyYAML reading to compare with
		}
		if err != nil {
			t.Fatal(err)
		}
		withGolden++
		var want any
		dec := json.NewDecoder(bytes.NewReader(golden))
		dec.UseNumber()
		if err := dec.Decode(&want); err != nil {
			t.Fatal(err)
		}
		if canonical(t, got) != canonical(t, want) {
			t.Errorf("%s: this reader and PyYAML disagree\n got  %s\n want %s", f, canonical(t, got), canonical(t, want))
		}
	}
	if withGolden == 0 {
		t.Fatal("no scenario file was compared with a golden")
	}
}

func TestEveryGoldenHasAScenarioFile(t *testing.T) {
	goldens, _ := filepath.Glob(filepath.Join(goldenDir, "*.json"))
	if len(goldens) == 0 {
		t.Fatal("no goldens")
	}
	for _, g := range goldens {
		y := filepath.Join(scenarioDir, strings.TrimSuffix(filepath.Base(g), ".json")+".yaml")
		if _, err := os.Stat(y); err != nil {
			t.Errorf("%s has no scenario file: %v", g, err)
		}
	}
}

func parse(t *testing.T, src string) any {
	t.Helper()
	v, err := ParseYAML(src)
	if err != nil {
		t.Fatalf("%v\n%s", err, src)
	}
	return v
}

func TestTheSubsetReadsTheFormsTheScenariosUse(t *testing.T) {
	got := parse(t, "# header\nname: a b (c, d)\nvars:\n  n: 1000000000000000001\n  f: 1.5\n  t: true\n  s: 'it''s'\n  d: \"a\\\\b\\n\"\n  z: ~\nlist:\n  - one\n  - 'two'\n  - x: 1\n    y: [1, 'a', {k: v}]\n  - {a: 1, b: [x, y]}\n")
	want := map[string]any{
		"name": "a b (c, d)",
		"vars": map[string]any{"n": int64(bigNumber), "f": halfPlus, "t": true, "s": "it's", "d": "a\\b\n", "z": nil},
		"list": []any{"one", "two", map[string]any{"x": int64(1), "y": []any{int64(1), "a", map[string]any{"k": "v"}}}, map[string]any{"a": int64(1), "b": []any{"x", "y"}}},
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got  %#v\nwant %#v", got, want)
	}
}

func TestTheBooleanSpellingsOfYAML11AreRead(t *testing.T) {
	got := parse(t, "a: [true, True, TRUE, false, False, FALSE, null, Null, NULL, ~]\n")
	want := map[string]any{"a": []any{true, true, true, false, false, false, nil, nil, nil, nil}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got %#v", got)
	}
}

// Each reading is what PyYAML 6.0.3's yaml.safe_load returned for the same text (run through python3).
func TestTheNumberFormsAndQuotesInsidePlainScalarsReadAsPyYAMLReadsThem(t *testing.T) {
	for in, want := range map[string]any{
		"a: 1.5e3":          "1.5e3",
		"a: -.5":            "-.5",
		"a: 1e3":            "1e3",
		"a: 5.":             float64(five),
		"a: .5":             pointFive,
		"a: 1.5e+3":         float64(fifteenHundred),
		"a: x \"y # z\"":    "x \"y",
		"a: it 'x # y'":     "it 'x",
		"a: +5":             int64(five),
		"a: -0":             int64(0),
		"a: 'q' # c":        "q",
		"a:   it's":         "it's",
		"a: [x \"y\", 'z']": []any{"x \"y\"", "z"},
	} {
		v, err := ParseYAML(in + "\n")
		if err != nil {
			t.Errorf("%q: %v", in, err)
			continue
		}
		if got := v.(map[string]any)["a"]; !reflect.DeepEqual(got, want) {
			t.Errorf("%q: got %#v, want %#v", in, got, want)
		}
	}
}

func TestCRLFLineBreaksAreRead(t *testing.T) {
	got := parse(t, "a: 1\r\nb:\r\n  - x\r\n")
	want := map[string]any{"a": int64(1), "b": []any{"x"}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got %#v", got)
	}
}

func TestANoBreakSpaceAfterAValueIsPartOfTheValue(t *testing.T) {
	got := parse(t, "a: x\u00a0\n")
	if v := got.(map[string]any)["a"]; v != "x\u00a0" {
		t.Fatalf("got %q: only the space character is trimmed", v)
	}
}

func TestAHashInsideQuotesIsNotAComment(t *testing.T) {
	got := parse(t, "a: 'x # y'  # c\nb: \"p#q\"\nc: plain # gone\n")
	want := map[string]any{"a": "x # y", "b": "p#q", "c": "plain"}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got %#v", got)
	}
}

func TestWhatTheSubsetDoesNotReadIsAnErrorThatNamesTheLine(t *testing.T) {
	for name, c := range map[string]struct{ src, want string }{
		"yes is a boolean":       {"a: yes\n", "line 1"},
		"off is a boolean":       {"a: [off]\n", "line 1"},
		"leading zero":           {"a: 010\n", "leading zero"},
		"hex":                    {"a: 0x1f\n", "quote it"},
		"an anchor":              {"a: &x 1\n", "anchor"},
		"an alias":               {"a: *x\n", "alias"},
		"a tag":                  {"a: !!str 1\n", "tag"},
		"a block scalar":         {"a: |\n  text\n", "block scalar"},
		"a tab indent":           {"a:\n\tb: 1\n", "tab"},
		"a duplicate key":        {"a: 1\na: 2\n", "twice"},
		"a duplicate flow key":   {"a: {k: 1, k: 2}\n", "twice"},
		"colon in plain":         {"a: x: y\n", "quote it"},
		"unclosed flow list":     {"a: [1, 2\n", "not closed"},
		"unclosed flow map":      {"a: {k: 1\n", "not closed"},
		"unclosed quote":         {"a: 'x\n", "does not end"},
		"a list at its key":      {"a:\n- x\n", "same indentation"},
		"a document marker":      {"---\na: 1\n", "document marker"},
		"an indented document":   {"  a: 1\n", "indented"},
		"a key that is no key":   {"a b: 1\n", "plain key"},
		"an empty document":      {"# nothing\n", "empty"},
		"a bad escape":           {"a: \"\\q\"\n", "escape"},
		"text after a quote":     {"a: 'x' y\n", "after the value"},
		"an integer too large":   {"a: 99999999999999999999\n", "64 bits"},
		"an underscored number":  {"a: 1_000\n", "quote it"},
		"inf":                    {"a: .inf\n", "quote it"},
		"a signed inf":           {"a: -.inf\n", "quote it"},
		"nan":                    {"a: .NaN\n", "quote it"},
		"a base-60 number":       {"a: 1:30\n", "quote it"},
		"a signed hex":           {"a: -0x10\n", "quote it"},
		"a signed binary":        {"a: +0b1\n", "quote it"},
		"a date":                 {"a: 2024-01-01\n", "quote it"},
		"a date and time":        {"a: 2024-01-01T10:00:00Z\n", "quote it"},
		"an integer key":         {"1: x\n", "quote it"},
		"a boolean key":          {"true: x\n", "quote it"},
		"a null key":             {"null: x\n", "quote it"},
		"an on key":              {"on: x\n", "boolean"},
		"a float key":            {"1.5: x\n", "quote it"},
		"a flow key with colon":  {"a: {b:1}\n", "not `key: value`"},
		"a lone =":               {"a: =\n", "quote it"},
		"the merge key":          {"a: <<\n", "merge key"},
		"a tab in a scalar":      {"a: a\tb\n", "tab"},
		"a tab after a value":    {"a: x\t\n", "tab"},
		"a tab in a flow list":   {"a: [1,\t2]\n", "tab"},
		"a tab-only line":        {"a: x\n\t\nb: y\n", "tab"},
		"a lone CR":              {"a: b\rc\n", "carriage return"},
		"a CR in quotes":         {"a: 'b\r'\n", "carriage return"},
		"a control character":    {"a: x\x01y\n", "U+0001"},
		"DEL":                    {"a: x\x7fy\n", "U+007F"},
		"NEL":                    {"a: x\u0085y\n", "U+0085"},
		"a line separator":       {"a: x\u2028y\n", "U+2028"},
		"a byte order mark":      {"\ufeffa: 1\n", "U+FEFF"},
		"invalid UTF-8":          {"a: \xff\n", "UTF-8"},
		"a ? in a flow scalar":   {"a: [a?b]\n", "flow collection"},
		"a { in a flow scalar":   {"a: [a{b]\n", "flow collection"},
		"a [ in a flow scalar":   {"a: {k: a[b}\n", "flow collection"},
		"a nested dash list":     {"- - x\n", "on the dash's line"},
		"a dash item then -":     {"a:\n  - - x\n", "on the dash's line"},
		"a value starting - ":    {"a: - x\n", "quote it"},
		"a lone dash value":      {"a: -\n", "quote it"},
		"a value starting ,":     {"a: ,x\n", "quote it"},
		"a value starting ]":     {"a: ]x\n", "quote it"},
		"a float with _":         {"a: 1_0.5\n", "quote it"},
		"a float with _ after .": {"a: 1.5_0\n", "quote it"},
		"a point float with _":   {"a: .5_0\n", "quote it"},
		"a signed float with _":  {"a: -1_0.5\n", "quote it"},
		"a float list with _":    {"a: [1_0.5]\n", "quote it"},
		"a flow integer key":     {"a: {1: x}\n", "quote it"},
	} {
		_, err := ParseYAML(c.src)
		if err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("%s: err = %v, want it to hold %q", name, err, c.want)
		}
	}
}

// Python's string.Template.safe_substitute, the cases run through python3 3.14 (the expected text is what it returned).
func TestSubstituteIsPythonsSafeSubstitute(t *testing.T) {
	vars := map[string]any{"friend_id": int64(five), "x": "y", "b": int64(1), "foo": int64(1), "_a1": int64(seven), "1a": int64(three), "ab": "ab", "Q": "Q"}
	for in, want := range map[string]string{
		"friend ${friend_id} ok": "friend 5 ok",
		"$friend_id.x":           "5.x",
		"$$friend_id":            "$friend_id",
		"a$":                     "a$",
		"a$ b":                   "a$ b",
		"${unknown} ${x}":        "${unknown} y",
		"cost $5":                "cost $5",
		"$_a1":                   "7",
		"$1a":                    "$1a",
		"^foo$":                  "^foo$",
		"x$$":                    "x$",
		"${ x}":                  "${ x}",
		"$x-y":                   "y-y",
		"${ab}${ab}":             "abab",
	} {
		if got := Substitute(in, vars); got != want {
			t.Errorf("Substitute(%q) = %q, want %q", in, got, want)
		}
	}
}

func TestAStringThatIsExactlyOneVariableKeepsItsType(t *testing.T) {
	vars := map[string]any{"id": int64(answer), "name": "n", "flag": true}
	if got := Substitute("${id}", vars); got != int64(answer) {
		t.Errorf("got %#v", got)
	}
	if got := Substitute("${missing}", vars); got != "${missing}" {
		t.Errorf("got %#v", got)
	}
	if got := Substitute("id ${id}", vars); got != "id 42" {
		t.Errorf("got %#v", got)
	}
	if got := Substitute("$flag", vars); got != "True" {
		t.Errorf("a boolean in a string is Python's True: %#v", got)
	}
	in := map[string]any{"a": []any{"${id}", map[string]any{"k": "$name!"}}, "n": int64(1)}
	want := map[string]any{"a": []any{int64(answer), map[string]any{"k": "n!"}}, "n": int64(1)}
	if got := Substitute(in, vars); !reflect.DeepEqual(got, want) {
		t.Errorf("got %#v", got)
	}
}

func TestAListOrMappingVariableStaysAsWrittenInsideAString(t *testing.T) {
	vars := map[string]any{"l": []any{int64(1)}, "m": map[string]any{"k": "v"}}
	if got := Substitute("x ${l} $m", vars); got != "x ${l} $m" {
		t.Errorf("got %q", got)
	}
}

func TestANumberFromAReplyOrANullIsWrittenAsPythonsStrWritesIt(t *testing.T) {
	vars := map[string]any{"f": halfPlus, "whole": json.Number("77"), "frac": json.Number("1.50"), "nothing": nil}
	if got := Substitute("a ${f} b $whole c ${frac} d $nothing e $absent", vars); got != "a 1.5 b 77 c 1.5 d None e $absent" {
		t.Errorf("got %q", got)
	}
}

func TestAScenarioLoadsItsStepsWithTheVarsPutIn(t *testing.T) {
	sc, err := ParseScenario("name: n\ndescription: d\nvars:\n  id: 7\nsteps:\n  - name: a\n    inject: {msg: M, id: '${id}', txt: 'u-${id}'}\n  - name: b\n    expect_log: {pattern: 'x${id}', timeout: 5}\n    diagnose: ['p', 'q']\n  - name: c\n    fire: {action: A}\n    save: {pid: party_id}\n")
	if err != nil {
		t.Fatal(err)
	}
	if sc.Name != "n" || sc.Description != "d" || len(sc.Steps) != threeSteps || sc.Vars["id"] != int64(seven) {
		t.Fatalf("%+v", sc)
	}
	if got := sc.Steps[0]; got.Kind != KindInject || got.Spec["id"] != int64(seven) || got.Spec["txt"] != "u-7" {
		t.Errorf("step 0: %+v", got)
	}
	if got := sc.Steps[1]; got.Kind != KindExpectLog || got.Spec["pattern"] != "x7" || got.Spec["timeout"] != int64(five) || !reflect.DeepEqual(got.Diagnose, []string{"p", "q"}) {
		t.Errorf("step 1: %+v", got)
	}
	if got := sc.Steps[fireStep]; got.Kind != KindFire || got.Save["pid"] != "party_id" {
		t.Errorf("step 2: %+v", got)
	}
}

func TestAScenarioThatIsNotWellFormedIsRefused(t *testing.T) {
	for name, src := range map[string]string{
		"no name":                      "steps:\n  - name: a\n    wait_log: {pattern: x}\n",
		"no steps":                     "name: n\n",
		"a step with no name":          "name: n\nsteps:\n  - wait_log: {pattern: x}\n",
		"a step with no kind":          "name: n\nsteps:\n  - name: a\n",
		"two kinds":                    "name: n\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n    fire: {action: y}\n",
		"a kind with a scalar":         "name: n\nsteps:\n  - name: a\n    wait_log: x\n",
		"steps that are not a list":    "name: n\nsteps: x\n",
		"a step that is not a mapping": "name: n\nsteps:\n  - x\n",
		"server":                       "name: n\nserver: x\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n",
		"peers":                        "name: n\npeers: x\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n",
		"vars that are a list":         "name: n\nvars: [a]\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n",
		"save that is a list":          "name: n\nsteps:\n  - name: a\n    fire: {action: x}\n    save: [a]\n",
		"diagnose that is text":        "name: n\nsteps:\n  - name: a\n    expect_log: {pattern: x}\n    diagnose: p\n",
		"diagnose with a number":       "name: n\nsteps:\n  - name: a\n    expect_log: {pattern: x}\n    diagnose: [1]\n",
	} {
		if _, err := ParseScenario(src); err == nil {
			t.Errorf("%s: loaded", name)
		}
	}
}

// testdata/differential/probes.json is 5335 small YAML texts (the values of a list of spellings put in six contexts, keys,
// structure and error shapes, tab, control-character and flow-scalar variations, a seeded fuzz of 2500 short strings and 1500
// small structured documents); testdata/differential/pyyaml.json is what PyYAML 6.0.3's yaml.safe_load made of each: {"ok":false}
// when it raised, else {"ok":true,"v":...} with every value tagged by its type ({"i":"5"} an integer, {"f":"1.5"} a float,
// {"s":"x"} text, {"b":true}, {"n":1} null, [..] a list, {"m":{..}} a mapping), written by python3 from probes.json.
// The reader may refuse a text PyYAML reads, and must refuse what PyYAML refuses; where it reads a text, it must read it as
// PyYAML does (a float by its value).
const differentialDir = "testdata/differential"

type taggedReading struct {
	OK bool            `json:"ok"`
	V  json.RawMessage `json:"v"`
}

func tagged(v any) any {
	switch t := v.(type) {
	case nil:
		return map[string]any{"n": float64(1)}
	case bool:
		return map[string]any{"b": t}
	case int64:
		return map[string]any{"i": strconv.FormatInt(t, decimal)}
	case float64:
		return map[string]any{"f": t}
	case string:
		return map[string]any{"s": t}
	case []any:
		out := []any{}
		for _, x := range t {
			out = append(out, tagged(x))
		}
		return out
	case map[string]any:
		m := map[string]any{}
		for k, x := range t {
			m[k] = tagged(x)
		}
		return map[string]any{"m": m}
	}
	return map[string]any{"other": fmt.Sprintf("%T", v)}
}

// floatsByValue turns the {"f":"1.5"} of the golden into {"f":1.5} so the two compare by value.
func floatsByValue(v any) any {
	switch t := v.(type) {
	case map[string]any:
		if f, ok := t["f"].(string); ok && len(t) == 1 {
			n, err := strconv.ParseFloat(f, bits64)
			if err != nil {
				return t
			}
			return map[string]any{"f": n}
		}
		out := map[string]any{}
		for k, x := range t {
			out[k] = floatsByValue(x)
		}
		return out
	case []any:
		out := []any{}
		for _, x := range t {
			out = append(out, floatsByValue(x))
		}
		return out
	}
	return v
}

func TestEveryDifferentialProbeIsReadAsPyYAMLReadsItOrRefused(t *testing.T) {
	var probes []string
	var want []taggedReading
	for name, dst := range map[string]any{"probes.json": &probes, "pyyaml.json": &want} {
		b, err := os.ReadFile(filepath.Join(differentialDir, name))
		if err != nil {
			t.Fatal(err)
		}
		if err := json.Unmarshal(b, dst); err != nil {
			t.Fatal(err)
		}
	}
	if len(probes) != len(want) || len(probes) < minProbes {
		t.Fatalf("%d probes, %d readings, want at least %d of each", len(probes), len(want), minProbes)
	}
	read, refused := 0, 0
	for i, p := range probes {
		got, err := ParseYAML(p)
		if err != nil {
			refused++
			continue
		}
		if !want[i].OK {
			t.Errorf("%q: PyYAML refuses this text and this reader reads it as %#v", p, got)
			continue
		}
		var ref any
		if err := json.Unmarshal(want[i].V, &ref); err != nil {
			t.Fatal(err)
		}
		a, _ := json.Marshal(tagged(got))
		var back any
		_ = json.Unmarshal(a, &back)
		if !reflect.DeepEqual(floatsByValue(back), floatsByValue(ref)) {
			t.Errorf("%q: this reader read %s, PyYAML read %s", p, a, want[i].V)
			continue
		}
		read++
	}
	if read < minProbes/halfDivisor {
		t.Errorf("only %d of %d probes were read (%d refused): the reader refuses too much to prove anything", read, len(probes), refused)
	}
}
