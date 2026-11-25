package gamelog

import (
	"errors"
	"fmt"
	"regexp"
)

// Query selects records. Every field that is set must match; an empty Query selects every record.
type Query struct {
	// Tag is the exact tag, without brackets ("NEVR.HOST", "SYSNET").
	Tag string
	// Event is the exact event of a main log record.
	Event string
	// Msg is a regular expression (Go syntax, not anchored) matched against the record's Msg. Its named groups are the captures
	// of each Hit (Hit.Str, Hit.Num).
	Msg string
}

// Hit is a record a query selected, with the captures of the query's message pattern.
type Hit struct {
	Record
	owner *Log
	index int
	names []string
	loc   []int
}

// Find returns the records the query selects, in log order. A query that selects nothing returns an empty list and no error;
// an invalid Msg pattern is an error.
func (l *Log) Find(q Query) ([]Hit, error) {
	var re *regexp.Regexp
	if q.Msg != "" {
		var err error
		if re, err = regexp.Compile(q.Msg); err != nil {
			return nil, fmt.Errorf("gamelog: the message pattern: %w", err)
		}
	}
	hits := []Hit{}
	for i, r := range l.records {
		if q.Tag != "" && r.Tag != q.Tag {
			continue
		}
		if q.Event != "" && r.Event != q.Event {
			continue
		}
		h := Hit{Record: r, owner: l, index: i}
		if re != nil {
			h.loc = re.FindStringSubmatchIndex(r.Msg)
			if h.loc == nil {
				continue
			}
			h.names = re.SubexpNames()
		}
		hits = append(hits, h)
	}
	return hits, nil
}

// Window returns the records strictly between two hits of l: neither hit is in it. It is itself a Log, so Find on it selects
// from that stretch of the run only, and a Window of it narrows further. Both hits must come from l's own Find, from first to
// last in log order.
func (l *Log) Window(from, to Hit) (*Log, error) {
	if from.owner != l || to.owner != l {
		return nil, errors.New("gamelog: a window needs two hits of the Log it is taken from")
	}
	if from.index >= to.index {
		return nil, fmt.Errorf("gamelog: the window starts at %s:%d and ends at %s:%d, which is not after it", from.File, from.Line, to.File, to.Line)
	}
	return &Log{records: l.records[from.index+1 : to.index]}, nil
}
