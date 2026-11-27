// Ported from nevr-runtime-three's tools/internal/harness (branch nevr-runtime-three/2875-readpass, 76afbbdf6), changed in the names of its test constants and in one field, Check.Record, which carries the message of the record a value was read from.
//
// Package harness reads one pass of a scenario run from the runtime's main log and checks each value the pass reports.
//
// Every value is a field of a log record the behaviour already writes (brief 20, acceptance 4): nothing here hooks the game.
// A value is found with gamelog's Find on a window of the log. A value no record holds, or that more than one record holds, is an
// error, so a pass that would read a different value than it was meant to read stops instead of reporting a guess. A value that
// differs from the one the pass expects is a failed check, which is a result, not an error.
package harness

import (
	"fmt"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
)

// Expect names one value a pass reads: the record that holds it, and the capture group of the record's message pattern that
// is the value. Want, when set, is the value the pass must read.
type Expect struct {
	// Name is the value's name in the result.
	Name string
	// Query selects the record. Its Msg pattern must have the named group Capture, which is the number the pass reads.
	Query gamelog.Query
	// Capture is the name of the group that holds the number.
	Capture string
	// Want, when set, is the number the pass must read. Nil reads the value without checking it.
	Want *float64
	// WantText, when set, makes the value a text: the capture is read as text and must equal WantText exactly (a tac mod's
	// name is the value). Want and WantText are not both set.
	WantText *string
}

// Check is one value a pass read: where it came from, and whether it matched Want or WantText (or had neither).
type Check struct {
	Name  string        `json:"name"`
	Value gamelog.Value `json:"value"`
	// Text is the text a text value read, and WantText what it had to equal; both are empty for a number.
	Text     string  `json:"text,omitempty"`
	WantText *string `json:"want_text,omitempty"`
	// Record is the message of the log record the value was read from, so the line is in the result and not only its place.
	Record string   `json:"record"`
	Want   *float64 `json:"want,omitempty"`
	OK     bool     `json:"ok"`
}

// PassResult is the values one pass read, in the order of its Expect list.
type PassResult struct {
	Checks []Check `json:"checks"`
}

// Failed reports whether any value of the pass did not match its Want.
func (r PassResult) Failed() bool {
	for _, c := range r.Checks {
		if !c.OK {
			return true
		}
	}
	return false
}

// ReadPass reads every expected value from window, which is one pass of a run: a Log that gamelog's Window narrowed to
// the records between two of the pass's markers. It returns an error when an expectation has no name, its query fails, its
// record is missing or ambiguous, both Want and WantText are set, its capture has no name or is not a group of the pattern
// (or did not take part in the match), or, for a number, the capture does not parse as one. A value that differs from its
// Want or WantText is a failed check in the result.
func ReadPass(window *gamelog.Log, expects []Expect) (PassResult, error) {
	var out PassResult
	for _, e := range expects {
		if e.Name == "" {
			return PassResult{}, fmt.Errorf("harness: an expected value needs a name")
		}
		hits, err := window.Find(e.Query)
		if err != nil {
			return PassResult{}, fmt.Errorf("harness: %s: %w", e.Name, err)
		}
		switch len(hits) {
		case 0:
			return PassResult{}, fmt.Errorf("harness: %s: no record in the pass (tag %q, event %q)", e.Name, e.Query.Tag, e.Query.Event)
		case 1:
		default:
			return PassResult{}, fmt.Errorf("harness: %s: %d records in the pass match, at %s:%d and %s:%d; a value is read from one record",
				e.Name, len(hits), hits[0].File, hits[0].Line, hits[1].File, hits[1].Line)
		}
		if e.Want != nil && e.WantText != nil {
			return PassResult{}, fmt.Errorf("harness: %s: set Want or WantText, not both", e.Name)
		}
		if e.WantText != nil {
			t, err := hits[0].Str(e.Capture)
			if err != nil {
				return PassResult{}, fmt.Errorf("harness: %s: %w", e.Name, err)
			}
			out.Checks = append(out.Checks, Check{Name: e.Name, Value: t, Text: t.Text, WantText: e.WantText, Record: hits[0].Msg, OK: t.Text == *e.WantText})
			continue
		}
		v, err := hits[0].Num(e.Capture)
		if err != nil {
			return PassResult{}, fmt.Errorf("harness: %s: %w", e.Name, err)
		}
		ok := e.Want == nil || *e.Want == *v.Number
		out.Checks = append(out.Checks, Check{Name: e.Name, Value: v, Record: hits[0].Msg, Want: e.Want, OK: ok})
	}
	return out, nil
}
