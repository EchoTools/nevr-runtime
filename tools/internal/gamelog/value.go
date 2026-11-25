package gamelog

import (
	"encoding/json"
	"fmt"
	"regexp"
	"strconv"
)

// Value is one captured value with the line it came from.
type Value struct {
	// Name is the name of the capture group.
	Name string `json:"name"`
	// Text is the captured text exactly as the line has it.
	Text string `json:"text"`
	// Number is the value as a number, set by Hit.Num and, in a hit's JSON, for a capture that is a decimal number.
	Number *float64 `json:"number,omitempty"`
	// File and Line are where the record that holds the text is.
	File string `json:"file"`
	Line int    `json:"line"`
	// Ts is the time of that record, as it is written there.
	Ts string `json:"ts"`
}

// numberSyntax is a decimal number: an optional sign, digits with an optional point, an optional exponent. It excludes what
// strconv.ParseFloat would also take (NaN, Inf, hexadecimal floats), which a log does not carry as numbers.
var numberSyntax = regexp.MustCompile(`^[+-]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?$`)

const (
	floatBits = 64
	// groupSpan is the length of the pair of offsets (start, end) a regexp match holds for each group.
	groupSpan = 2
)

// Str returns the text the named capture group took.
func (h Hit) Str(name string) (Value, error) {
	if name == "" {
		return Value{}, fmt.Errorf("%s:%d: a capture needs a name", h.File, h.Line)
	}
	for i, n := range h.names {
		if n != name {
			continue
		}
		start, end := h.loc[groupSpan*i], h.loc[groupSpan*i+1]
		if start < 0 {
			return Value{}, fmt.Errorf("%s:%d: the capture group %q did not take part in the match", h.File, h.Line, name)
		}
		return Value{Name: name, Text: h.Msg[start:end], File: h.File, Line: h.Line, Ts: h.Ts}, nil
	}
	return Value{}, fmt.Errorf("%s:%d: no capture group named %q (the groups are %q)", h.File, h.Line, name, h.names)
}

// Num returns the named capture group as a number. The text must be a decimal number (an optional sign, digits, an optional
// point and exponent) that fits a float64; anything else is an error naming the line.
func (h Hit) Num(name string) (Value, error) {
	v, err := h.Str(name)
	if err != nil {
		return Value{}, err
	}
	n, ok := parseNumber(v.Text)
	if !ok {
		return Value{}, fmt.Errorf("%s:%d: the capture %q is %q, which is not a decimal number", h.File, h.Line, name, v.Text)
	}
	v.Number = &n
	return v, nil
}

func parseNumber(text string) (float64, bool) {
	if !numberSyntax.MatchString(text) {
		return 0, false
	}
	n, err := strconv.ParseFloat(text, floatBits)
	if err != nil {
		return 0, false
	}
	return n, true
}

// hitJSON is the JSON form of a Hit.
type hitJSON struct {
	File     string           `json:"file"`
	Line     int              `json:"line"`
	Format   Format           `json:"format"`
	Ts       string           `json:"ts"`
	Level    string           `json:"level"`
	Tag      string           `json:"tag"`
	Event    string           `json:"event"`
	Msg      string           `json:"msg"`
	Captures map[string]Value `json:"captures"`
}

// MarshalJSON writes the record's place and header and each capture that took part, every one with its file and line.
func (h Hit) MarshalJSON() ([]byte, error) {
	out := hitJSON{File: h.File, Line: h.Line, Format: h.Format, Ts: h.Ts, Level: h.Level, Tag: h.Tag, Event: h.Event, Msg: h.Msg, Captures: map[string]Value{}}
	for _, name := range h.names {
		if name == "" {
			continue
		}
		v, err := h.Str(name)
		if err != nil {
			continue
		}
		if n, ok := parseNumber(v.Text); ok {
			v.Number = &n
		}
		out.Captures[name] = v
	}
	return json.Marshal(out)
}
