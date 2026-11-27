package gameharness

import (
	"encoding/json"
	"fmt"
	"math"
	"sort"
	"strconv"
	"strings"
)

// The scenario steps compare values that come from two places: the YAML file (int64, float64, string, bool, nil, []any,
// map[string]any, see ParseYAML) and the control endpoint's JSON replies (decoded with UseNumber, so a number is a json.Number
// and an integer stays an integer). The Python runner compared them with Python's own rules (==, str(), int(), bool()); the
// helpers here give the same answers for the values scenarios hold, so the social scenarios run unchanged (ADR 0052
// decision 1). Where a corner of Python's rules is not reproduced, the helper says so: an integer above the int64 maximum is read as
// a float, so int() of one is not exact (the endpoint's 64-bit ids are below it today); repr writes a control character raw.

// floatBits is the width of the floats the helpers parse and format.
const floatBits = 64

// decimalBase is the base integers are written in.
const decimalBase = 10

// pyNumber is a number as a pair: an integer when it has no fraction, else a float. Python's bool is an int, and so is here.
type pyNumber struct {
	isInt bool
	i     int64
	f     float64
}

func (n pyNumber) float() float64 {
	if n.isInt {
		return float64(n.i)
	}
	return n.f
}

// asNumber reads a value as a number: int64, float64, bool, or a json.Number.
func asNumber(v any) (pyNumber, bool) {
	switch x := v.(type) {
	case int64:
		return pyNumber{isInt: true, i: x}, true
	case int:
		return pyNumber{isInt: true, i: int64(x)}, true
	case float64:
		return pyNumber{f: x}, true
	case bool:
		if x {
			return pyNumber{isInt: true, i: 1}, true
		}
		return pyNumber{isInt: true}, true
	case json.Number:
		if i, err := strconv.ParseInt(x.String(), decimalBase, floatBits); err == nil {
			return pyNumber{isInt: true, i: i}, true
		}
		if f, err := x.Float64(); err == nil {
			return pyNumber{f: f}, true
		}
	}
	return pyNumber{}, false
}

// truthy is Python's bool(): nil, false, zero, the empty string, list and map are false.
func truthy(v any) bool {
	switch x := v.(type) {
	case nil:
		return false
	case string:
		return x != ""
	case []any:
		return len(x) > 0
	case map[string]any:
		return len(x) > 0
	}
	if n, ok := asNumber(v); ok {
		return n.float() != 0
	}
	return true
}

// pyEqual is Python's ==, for the values a scenario holds: numbers (a bool is the integer it stands for) compare by value, strings
// by text, nil only with nil, lists and maps element by element.
func pyEqual(a, b any) bool {
	if na, ok := asNumber(a); ok {
		nb, ok := asNumber(b)
		if !ok {
			return false
		}
		if na.isInt && nb.isInt {
			return na.i == nb.i
		}
		return na.float() == nb.float()
	}
	switch x := a.(type) {
	case nil:
		return b == nil
	case string:
		y, ok := b.(string)
		return ok && x == y
	case []any:
		y, ok := b.([]any)
		if !ok || len(x) != len(y) {
			return false
		}
		for i := range x {
			if !pyEqual(x[i], y[i]) {
				return false
			}
		}
		return true
	case map[string]any:
		y, ok := b.(map[string]any)
		if !ok || len(x) != len(y) {
			return false
		}
		for k, v := range x {
			w, present := y[k]
			if !present || !pyEqual(v, w) {
				return false
			}
		}
		return true
	}
	return false
}

// pyStr is Python's str() of a value: True, False, None, an integer's digits, a float with its fraction (5.0), a string as it is.
// A list or map is written as pyRepr writes it.
func pyStr(v any) string {
	if s, ok := v.(string); ok {
		return s
	}
	return pyRepr(v)
}

// pyRepr is Python's repr() of a value, as far as the detail text of a failed step needs it: a string in single quotes (without
// Python's choice of double quotes when the text holds one), a map in the order of its sorted keys (Python keeps insertion order,
// which a Go map does not).
func pyRepr(v any) string {
	switch x := v.(type) {
	case nil:
		return "None"
	case bool:
		if x {
			return "True"
		}
		return "False"
	case string:
		return "'" + strings.ReplaceAll(strings.ReplaceAll(x, `\`, `\\`), "'", `\'`) + "'"
	case []any:
		parts := make([]string, len(x))
		for i, e := range x {
			parts[i] = pyRepr(e)
		}
		return "[" + strings.Join(parts, ", ") + "]"
	case map[string]any:
		keys := make([]string, 0, len(x))
		for k := range x {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		parts := make([]string, len(keys))
		for i, k := range keys {
			parts[i] = pyRepr(k) + ": " + pyRepr(x[k])
		}
		return "{" + strings.Join(parts, ", ") + "}"
	}
	if n, ok := asNumber(v); ok {
		if n.isInt {
			return strconv.FormatInt(n.i, decimalBase)
		}
		text := strconv.FormatFloat(n.f, 'g', -1, floatBits)
		if !strings.ContainsAny(text, ".eEIN") && !math.IsInf(n.f, 0) {
			text += ".0"
		}
		return text
	}
	return fmt.Sprint(v)
}

// pyInt is Python's int() of a value: a number truncated, a bool as 0 or 1, a string of decimal digits (with an optional sign and
// the spaces int() allows around it). Anything else is an error, which a step reports as its failure.
func pyInt(v any) (int64, error) {
	if s, ok := v.(string); ok {
		n, err := strconv.ParseInt(strings.TrimSpace(s), decimalBase, floatBits)
		if err != nil {
			return 0, fmt.Errorf("%s is not an integer", pyRepr(v))
		}
		return n, nil
	}
	n, ok := asNumber(v)
	if !ok {
		return 0, fmt.Errorf("%s is not an integer", pyRepr(v))
	}
	if n.isInt {
		return n.i, nil
	}
	if math.IsNaN(n.f) || math.IsInf(n.f, 0) {
		return 0, fmt.Errorf("%s is not an integer", pyRepr(v))
	}
	return int64(n.f), nil
}

// pyFloat is Python's float() of a number or a numeric string.
func pyFloat(v any) (float64, error) {
	if s, ok := v.(string); ok {
		f, err := strconv.ParseFloat(strings.TrimSpace(s), floatBits)
		if err != nil {
			return 0, fmt.Errorf("%s is not a number", pyRepr(v))
		}
		return f, nil
	}
	n, ok := asNumber(v)
	if !ok {
		return 0, fmt.Errorf("%s is not a number", pyRepr(v))
	}
	return n.float(), nil
}
