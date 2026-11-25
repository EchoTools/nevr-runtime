// Package gamelog reads the logs a harness run left behind and returns values together with the exact line each came from.
//
// Two kinds of file are read, and both only for reading: the runtime's main log, `<nevr root>/logs/nevr-<UTC>.jsonl`, one JSON
// object per line, written by several writers into one file (docs/standards/logging.md, Rule 17; the record schema is ADR 0027),
// and the game's own text log, `_local/r14logs/[r14(...)]-...log`, one "[MM-DD-YYYY] [HH:MM:SS]: text" record per line. A main
// log that rotated is `nevr-<UTC>.<n>.jsonl`, with n=1 the oldest, then the live `nevr-<UTC>.jsonl`; OpenMain reads them in that
// order as one log.
//
// The package fails loudly. A log that is missing, a directory or unreadable is an error, never an empty result. A line that
// cannot be read is a *ParseError naming file:line, never skipped. The one thing reported without failing is a last line that
// the writer was cut off in the middle of (a process killed while it wrote): it is a Problem with Truncated set, and Problems
// lists it, so a caller that cares sees it and a caller that does not is not stopped by the normal end of a killed run.
//
// Find selects records by tag, event and a message pattern. A hit gives its captures as Values, each with the file and line it
// came from, and a hit marshals to JSON with them. Window takes the records strictly between two hits, so the values of one
// pass of a run are read from that pass only.
package gamelog

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

// Format names the writer of a log file.
type Format string

const (
	// FormatJSONL is the runtime's main log.
	FormatJSONL Format = "jsonl"
	// FormatR14 is the game's own text log.
	FormatR14 Format = "r14"
)

const (
	jsonlSuffix  = ".jsonl"
	decimalBase  = 10
	intBits      = 0 // strconv.ParseUint: the size of uint
	rotatedGroup = 1 // the capture group of the rotation number
	tagGroup     = 1 // the capture group of a tag
)

// Record is one log record. File and Line say where it is; Line is the 1-based line of the file on which the record starts.
type Record struct {
	File   string
	Line   int
	Format Format
	// Ts is the record's time as written: the "ts" of a main log record (UTC, RFC 3339), or "MM-DD-YYYY HH:MM:SS" of a game
	// log record (the game's own clock, no zone).
	Ts    string
	Level string
	// Tag is the subsystem tag without brackets, from the "tag" key of a main log record, else the bracketed word a message
	// starts with ("[NEVR.PATCH] boot ..."), else empty.
	Tag string
	// Event is the "event" key of a main log record, empty for a record that has none and for every game log record.
	Event string
	// Msg is the "msg" key of a main log record as written, or the text after the prefix of a game log record, its continuation
	// lines joined to it with "\n".
	Msg string
	// Fields is every key of a main log record, numbers as json.Number. It is nil for a game log record.
	Fields map[string]any
}

// Problem is something the reader reports and does not turn into a record.
type Problem struct {
	File string
	Line int
	// Reason is what is wrong with the line.
	Reason string
	// Truncated is set for a last line that has no newline and is not a whole record: the writer stopped in the middle of it.
	Truncated bool
}

// ParseError is a line that cannot be read. Its text names file:line.
type ParseError struct {
	File   string
	Line   int
	Reason string
}

func (e *ParseError) Error() string {
	return fmt.Sprintf("%s:%d: %s", e.File, e.Line, e.Reason)
}

// Log is the records of one run's logs, oldest first. It is read-only after it is made; Find and Window take it as it is.
type Log struct {
	records  []Record
	problems []Problem
}

// Records returns the records in file order. The caller must not change them.
func (l *Log) Records() []Record { return l.records }

// Problems returns what the reader reported without failing (see the package comment). A Log made by Window has none: the
// problems of a file are on the Log that read it.
func (l *Log) Problems() []Problem { return l.problems }

// OpenMain reads the main log whose live file is livePath, with the rotated files of the same run beside it. The live file
// must exist; a rotated file that exists must be readable. It never writes.
func OpenMain(livePath string) (*Log, error) {
	files, err := mainFiles(livePath)
	if err != nil {
		return nil, err
	}
	log := &Log{}
	for _, f := range files {
		if err := readJSONL(f, log); err != nil {
			return nil, err
		}
	}
	return log, nil
}

// OpenR14 reads one game text log. It never writes.
func OpenR14(path string) (*Log, error) {
	log := &Log{}
	if err := readR14(path, log); err != nil {
		return nil, err
	}
	return log, nil
}

// mainFiles lists the files of a main log in reading order: the rotated files by their number, then the live file.
func mainFiles(livePath string) ([]string, error) {
	dir, base := filepath.Split(livePath)
	if !strings.HasSuffix(base, jsonlSuffix) {
		return []string{livePath}, nil
	}
	rotated := regexp.MustCompile(`^` + regexp.QuoteMeta(strings.TrimSuffix(base, jsonlSuffix)) + `\.([0-9]+)` + regexp.QuoteMeta(jsonlSuffix) + `$`)
	entries, err := os.ReadDir(filepath.Dir(livePath))
	if err != nil {
		return nil, fmt.Errorf("gamelog: list the directory of %s: %w", livePath, err)
	}
	type numbered struct {
		n    uint64
		path string
	}
	var found []numbered
	for _, e := range entries {
		m := rotated.FindStringSubmatch(e.Name())
		if m == nil || e.IsDir() {
			continue
		}
		n, err := strconv.ParseUint(m[rotatedGroup], decimalBase, intBits)
		if err != nil {
			return nil, fmt.Errorf("gamelog: the rotation number of %s: %w", e.Name(), err)
		}
		found = append(found, numbered{n, filepath.Join(dir, e.Name())})
	}
	sort.Slice(found, func(i, j int) bool { return found[i].n < found[j].n })
	files := make([]string, 0, len(found)+1)
	for _, f := range found {
		files = append(files, f.path)
	}
	return append(files, livePath), nil
}

// bracketTag is the word in the brackets a message starts with, or "".
var bracketTag = regexp.MustCompile(`^\[([A-Za-z][A-Za-z0-9_.\-]*)\]`)

func tagOf(msg string) string {
	if m := bracketTag.FindStringSubmatch(msg); m != nil {
		return m[tagGroup]
	}
	return ""
}

var errNotText = errors.New("is not text")
