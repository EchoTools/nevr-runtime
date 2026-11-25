package gamelog

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"regexp"
	"strings"
)

// forEachLine calls fn for each line of the file, with its 1-based number, its text without the line end ("\n" or "\r\n"), and
// whether a newline ended it. It reads with no limit on a line's length (a game profile update is tens of kilobytes) and
// stops at the first error of fn or of the read.
func forEachLine(path string, fn func(line int, text string, terminated bool) error) error {
	f, err := os.Open(path)
	if err != nil {
		return fmt.Errorf("gamelog: open %s: %w", path, err)
	}
	defer f.Close()
	r := bufio.NewReader(f)
	for line := 1; ; line++ {
		text, err := r.ReadString('\n')
		if err != nil && !errors.Is(err, io.EOF) {
			return fmt.Errorf("gamelog: read %s: %w", path, err)
		}
		if text == "" && errors.Is(err, io.EOF) {
			return nil
		}
		terminated := strings.HasSuffix(text, "\n")
		text = strings.TrimSuffix(strings.TrimSuffix(text, "\n"), "\r")
		if ferr := fn(line, text, terminated); ferr != nil {
			return ferr
		}
		if errors.Is(err, io.EOF) {
			return nil
		}
	}
}

// readJSONL appends the records of one main log file to log.
func readJSONL(path string, log *Log) error {
	return forEachLine(path, func(line int, text string, terminated bool) error {
		rec, err := parseJSONL(path, line, text)
		if err == nil {
			log.records = append(log.records, rec)
			return nil
		}
		if !terminated {
			// The writer was stopped in the middle of its last line.
			log.problems = append(log.problems, Problem{File: path, Line: line, Reason: err.Error(), Truncated: true})
			return nil
		}
		return &ParseError{File: path, Line: line, Reason: err.Error()}
	})
}

// parseJSONL reads one line of a main log: exactly one JSON object, whose header keys are text when they are present.
func parseJSONL(path string, line int, text string) (Record, error) {
	if text == "" {
		return Record{}, errors.New("an empty line in a log of JSON records")
	}
	dec := json.NewDecoder(strings.NewReader(text))
	dec.UseNumber()
	var value any
	if err := dec.Decode(&value); err != nil {
		return Record{}, fmt.Errorf("not JSON: %w", err)
	}
	if _, err := dec.Token(); !errors.Is(err, io.EOF) {
		return Record{}, errors.New("more than one JSON value on the line")
	}
	fields, ok := value.(map[string]any)
	if !ok {
		return Record{}, errors.New("a JSON value that is not an object")
	}
	rec := Record{File: path, Line: line, Format: FormatJSONL, Fields: fields}
	for _, h := range []struct {
		key string
		dst *string
	}{{"ts", &rec.Ts}, {"level", &rec.Level}, {"tag", &rec.Tag}, {"event", &rec.Event}, {"msg", &rec.Msg}} {
		if err := stringKey(fields, h.key, h.dst); err != nil {
			return Record{}, err
		}
	}
	if rec.Tag == "" {
		rec.Tag = tagOf(rec.Msg)
	}
	return rec, nil
}

// stringKey sets *dst to fields[key] when the key is present, and is an error when it is present and is not a JSON string.
func stringKey(fields map[string]any, key string, dst *string) error {
	v, present := fields[key]
	if !present {
		return nil
	}
	s, ok := v.(string)
	if !ok {
		return fmt.Errorf("the key %q %w", key, errNotText)
	}
	*dst = s
	return nil
}

// r14Prefix is the start of a game log record: the game's clock, a colon and a space.
var r14Prefix = regexp.MustCompile(`^\[([0-9]{2}-[0-9]{2}-[0-9]{4})\] \[([0-9]{2}:[0-9]{2}:[0-9]{2})\]: (.*)$`)

const (
	r14DateGroup = 1
	r14TimeGroup = 2
	r14TextGroup = 3
)

// readR14 appends the records of one game text log to log. A line with no prefix belongs to the record before it.
func readR14(path string, log *Log) error {
	var cur *Record
	flush := func() {
		if cur != nil {
			cur.Tag = tagOf(cur.Msg)
			log.records = append(log.records, *cur)
			cur = nil
		}
	}
	err := forEachLine(path, func(line int, text string, _ bool) error {
		if m := r14Prefix.FindStringSubmatch(text); m != nil {
			flush()
			cur = &Record{File: path, Line: line, Format: FormatR14, Ts: m[r14DateGroup] + " " + m[r14TimeGroup], Msg: m[r14TextGroup]}
			return nil
		}
		if cur == nil {
			return &ParseError{File: path, Line: line, Reason: "a line with no timestamp prefix and no record before it to continue"}
		}
		cur.Msg += "\n" + text
		return nil
	})
	if err != nil {
		return err
	}
	flush()
	return nil
}
