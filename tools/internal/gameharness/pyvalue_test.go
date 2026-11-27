package gameharness

import (
	"encoding/json"
	"math"
	"testing"
)

// The expected texts are what Python 3 printed for the same values.
func TestPyReprAndStrWriteValuesAsPythonDoes(t *testing.T) {
	for _, c := range []struct {
		in       any
		repr, st string
	}{
		{nil, "None", "None"},
		{true, "True", "True"},
		{false, "False", "False"},
		{int64(five), "5", "5"},
		{halfPlus, "1.5", "1.5"},
		{float64(five), "5.0", "5.0"},
		{json.Number("12"), "12", "12"},
		{json.Number("1.50"), "1.5", "1.5"},
		{"a'b", `'a\'b'`, "a'b"},
		{[]any{int64(1), "x", nil}, "[1, 'x', None]", "[1, 'x', None]"},
		{map[string]any{"b": int64(two), "a": true}, "{'a': True, 'b': 2}", "{'a': True, 'b': 2}"},
	} {
		if got := pyRepr(c.in); got != c.repr {
			t.Errorf("pyRepr(%#v) = %q, want %q", c.in, got, c.repr)
		}
		if got := pyStr(c.in); got != c.st {
			t.Errorf("pyStr(%#v) = %q, want %q", c.in, got, c.st)
		}
	}
}

func TestPyEqualIsPythonsEquals(t *testing.T) {
	for _, c := range []struct {
		a, b any
		want bool
	}{
		{int64(1), true, true},
		{int64(five), float64(five), true},
		{json.Number("5"), int64(five), true},
		{"5", int64(five), false},
		{nil, nil, true},
		{nil, int64(0), false},
		{"a", "a", true},
		{[]any{int64(1)}, []any{json.Number("1")}, true},
		{[]any{int64(1)}, []any{int64(1), int64(1)}, false},
		{map[string]any{"k": "v"}, map[string]any{"k": "v"}, true},
		{map[string]any{"k": "v"}, map[string]any{"k": "w"}, false},
	} {
		if got := pyEqual(c.a, c.b); got != c.want {
			t.Errorf("pyEqual(%#v, %#v) = %v", c.a, c.b, got)
		}
	}
}

func TestTruthyIsPythonsBool(t *testing.T) {
	for v, want := range map[string]bool{"": false, "x": true} {
		if truthy(v) != want {
			t.Errorf("truthy(%q)", v)
		}
	}
	for _, c := range []struct {
		v    any
		want bool
	}{
		{nil, false}, {int64(0), false}, {int64(five), true}, {0.0, false}, {json.Number("0"), false},
		{[]any{}, false}, {[]any{nil}, true}, {map[string]any{}, false}, {map[string]any{"k": nil}, true},
	} {
		if truthy(c.v) != c.want {
			t.Errorf("truthy(%#v)", c.v)
		}
	}
}

func TestPyIntAndPyFloatTakeWhatPythonTakes(t *testing.T) {
	for _, c := range []struct {
		in   any
		want int64
		ok   bool
	}{
		{int64(five), five, true}, {"7", seven, true}, {" 7 ", seven, true}, {"-3", -three, true}, {halfPlus, 1, true},
		{true, 1, true}, {json.Number("9"), nine, true}, {"x", 0, false}, {"1.5", 0, false}, {nil, 0, false},
		{[]any{}, 0, false}, {math.NaN(), 0, false}, {math.Inf(1), 0, false},
	} {
		got, err := pyInt(c.in)
		if (err == nil) != c.ok || (c.ok && got != c.want) {
			t.Errorf("pyInt(%#v) = %d, %v", c.in, got, err)
		}
	}
	if f, err := pyFloat("2.5"); err != nil || f != halfPlus+1 {
		t.Errorf("%v %v", f, err)
	}
	if _, err := pyFloat("soon"); err == nil {
		t.Error("a word is not a number")
	}
	if f, err := pyFloat(int64(five)); err != nil || f != five {
		t.Errorf("%v %v", f, err)
	}
}

const nine = 9

const two = 2
