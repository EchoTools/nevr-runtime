package gamelog_test

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
)

// The main log's records, one fixture line per writer of Rule 17 (docs/standards/logging.md): the host, the boot phase, the
// runtime's filter, the crash path, and a structured record of ADR 0027. The content is invented; the key sets are the real ones.
const (
	hostAttachLine = `{"event":"host_attach","level":"info","outcome":"accepted","pid":32,"run":"0000aaaa11112222","seq":0,"step":"image_check","tag":"NEVR.HOST","ts":"2030-01-02T03:04:05.302Z"}`
	bootLine       = `{"ts":"2030-01-02T03:04:05.748Z","run":"99-0123456789abcde","level":"info","src":"boot","msg":"[NEVR.PATCH] boot log opened run=99-0123456789abcde"}`
	filterLine     = `{"ts":"2030-01-02T03:04:06.506Z","run":"99-0123456789abcde","level":"info","msg":"[NEVR.PATCH] boot hooks installed ok=true"}`
	crashLine      = `{"tag":"NEVR.CRASH","event":"crash_record","level":"error","ts":"2030-01-02T03:04:10.001Z","run":"99-0123456789abcde","exception_code":"0xC0000005"}`
	structuredLine = `{"schema":1,"ts":"2030-01-02T03:04:08.250Z","run":"99-0123456789abcde","level":"info","tag":"NEVR.WS","event":"websocket_connected","msg":"websocket connected","conn_id":2,"uri":"wss://example.invalid/nevr"}`
	runtimeLine    = `{"event":"runtime_load","level":"info","outcome":"loaded","pid":32,"run":"0000aaaa11112222","tag":"NEVR.HOST","ts":"2030-01-02T03:04:07.100Z"}`
)

// The line numbers of mixedLines, in file order.
const (
	lineHostAttach = iota + 1
	lineBoot
	lineFilter
	lineCrash
	lineStructured
	lineRuntime
)

var mixedLines = []string{hostAttachLine, bootLine, filterLine, crashLine, structuredLine, runtimeLine}

// A game text log (_local/r14logs): "[MM-DD-YYYY] [HH:MM:SS]: text", a bracketed tag at the start of the text for most lines, and
// a line with no prefix when a message holds a newline.
var r14Lines = []string{
	"[01-02-2030] [03:04:27]: ======= Build: testbuild 100000 from //example/branch =======",
	"[01-02-2030] [03:04:27]: [SYSNET] Found Internet connection (IPv4)",
	"[01-02-2030] [03:04:28]: [NSUSER] LoginId: 00000000-0000-4000-8000-000000000001:",
	"",
	"[01-02-2030] [04:59:29]: server [203.0.113.5:6794] final ping 74ms",
	"[01-02-2030] [04:59:29]: server [203.0.113.6:6798] final ping 81ms",
}

const (
	r14LineBuild = iota + 1
	r14LineSysnet
	r14LineLoginID
	r14LineLoginIDContinued
	r14LinePingFirst
	r14LinePingSecond
)

const (
	filePerm     = 0o644
	dirPerm      = 0o755
	readOnlyPerm = 0o444
	noListPerm   = 0o111 // a directory whose files can be opened by name and whose names cannot be listed
	noPerm       = 0

	longLineBytes = 70000 // more than a bufio.Scanner's default 64 KiB token
)

// Line numbers and counts the cases below name.
const (
	lineSecond   = 2
	recordSpaced = 2 // the index of the record with trailing spaces in TestAGameLogRecordWithNoTextOrWithTrailingSpaces
	halfDivisor  = 2
	lineThird    = 3
	connID       = "2"
	frameMs      = 16.5
	frameCount   = 120
	frameDelta   = -3
	frameBig     = 1000
	passSamples  = 2
	sampleFirst  = 10
	sampleLast   = 11
	sampleOther  = 20
	sampleStray  = 99
	nRecords     = 3
	nHostsAround = 2 // the two records a window leaves out: its first and last hit
	pair         = 2
)

// writeLog writes lines to dir/name, each ending in terminator; the last line ends in lastTerminator.
func writeLog(t *testing.T, dir, name string, lines []string, terminator string) string {
	t.Helper()
	path := filepath.Join(dir, name)
	if err := os.WriteFile(path, []byte(strings.Join(lines, terminator)+terminator), filePerm); err != nil {
		t.Fatal(err)
	}
	return path
}

// failure is the panic value of must: a call that returned an error. guard turns it into t.Fatal in the test that deferred it.
type failure struct{ err error }

func must[T any](v T, err error) T {
	if err != nil {
		panic(failure{err})
	}
	return v
}

func guard(t *testing.T) {
	t.Helper()
	if r := recover(); r != nil {
		if f, ok := r.(failure); ok {
			t.Fatal(f.err)
		}
		panic(r)
	}
}

func TestMixedWriterMainLog(t *testing.T) {
	defer guard(t)
	t.Parallel()
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl", mixedLines, "\n")
	log := must(gamelog.OpenMain(path))

	t.Run("host records by tag", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Tag: "NEVR.HOST"}))
		if len(hits) != pair || hits[0].Line != lineHostAttach || hits[1].Line != lineRuntime {
			t.Fatalf("host hits = %+v, want lines %d and %d", hits, lineHostAttach, lineRuntime)
		}
		if hits[0].File != path || hits[0].Event != "host_attach" || hits[0].Ts != "2030-01-02T03:04:05.302Z" || hits[0].Format != gamelog.FormatJSONL {
			t.Fatalf("first host hit = %+v", hits[0].Record)
		}
	})
	t.Run("boot record: the tag comes from the message", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Tag: "NEVR.PATCH", Msg: `boot log opened run=(?P<run>\S+)`}))
		if len(hits) != 1 || hits[0].Line != lineBoot {
			t.Fatalf("boot hits = %+v", hits)
		}
		if got := must(hits[0].Str("run")); got.Text != "99-0123456789abcde" || got.Line != lineBoot || got.File != path {
			t.Fatalf("run value = %+v", got)
		}
	})
	t.Run("filter record, no tag key", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Tag: "NEVR.PATCH", Msg: `hooks installed ok=(?P<ok>\w+)`}))
		if len(hits) != 1 || hits[0].Line != lineFilter || hits[0].Level != "info" {
			t.Fatalf("filter hits = %+v", hits)
		}
	})
	t.Run("crash record by event", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Event: "crash_record"}))
		if len(hits) != 1 || hits[0].Line != lineCrash || hits[0].Level != "error" || hits[0].Tag != "NEVR.CRASH" {
			t.Fatalf("crash hits = %+v", hits)
		}
	})
	t.Run("structured record keeps its fields", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Tag: "NEVR.WS", Event: "websocket_connected"}))
		if len(hits) != 1 || hits[0].Line != lineStructured || hits[0].Msg != "websocket connected" {
			t.Fatalf("structured hits = %+v", hits)
		}
		if got, ok := hits[0].Fields["conn_id"].(json.Number); !ok || got.String() != connID {
			t.Fatalf("conn_id field = %#v", hits[0].Fields["conn_id"])
		}
	})
	t.Run("tag and event together are an and", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{Tag: "NEVR.HOST", Event: "runtime_load"}))
		if len(hits) != 1 || hits[0].Line != lineRuntime {
			t.Fatalf("hits = %+v", hits)
		}
	})
	t.Run("an empty query is every record in order", func(t *testing.T) {
		defer guard(t)
		hits := must(log.Find(gamelog.Query{}))
		if len(hits) != len(mixedLines) {
			t.Fatalf("got %d hits, want %d", len(hits), len(mixedLines))
		}
		for i, h := range hits {
			if h.Line != i+1 {
				t.Fatalf("hit %d is line %d", i, h.Line)
			}
		}
	})
}

func TestR14Log(t *testing.T) {
	defer guard(t)
	t.Parallel()
	path := writeLog(t, t.TempDir(), "[r14(client)]-[01-02-2030]_[03-04-05]_32.log", r14Lines, "\n")
	log := must(gamelog.OpenR14(path))

	hits := must(log.Find(gamelog.Query{Tag: "SYSNET"}))
	if len(hits) != 1 || hits[0].Line != r14LineSysnet || hits[0].Format != gamelog.FormatR14 || hits[0].Ts != "01-02-2030 03:04:27" {
		t.Fatalf("sysnet hits = %+v", hits)
	}
	if hits[0].Msg != "[SYSNET] Found Internet connection (IPv4)" {
		t.Fatalf("message = %q", hits[0].Msg)
	}

	t.Run("a line with no prefix continues the record before it", func(t *testing.T) {
		defer guard(t)
		login := must(log.Find(gamelog.Query{Tag: "NSUSER"}))
		if len(login) != 1 || login[0].Line != r14LineLoginID {
			t.Fatalf("login hits = %+v", login)
		}
		if want := "[NSUSER] LoginId: 00000000-0000-4000-8000-000000000001:\n"; login[0].Msg != want {
			t.Fatalf("message = %q, want %q", login[0].Msg, want)
		}
		if records := log.Records(); len(records) != len(r14Lines)-1 {
			t.Fatalf("got %d records, want one per prefixed line (%d)", len(records), len(r14Lines)-1)
		}
	})
	t.Run("a record with no tag has the empty tag", func(t *testing.T) {
		defer guard(t)
		pings := must(log.Find(gamelog.Query{Msg: `final ping (?P<ms>\d+)ms`}))
		if len(pings) != pair || pings[0].Line != r14LinePingFirst || pings[1].Line != r14LinePingSecond || pings[0].Tag != "" {
			t.Fatalf("ping hits = %+v", pings)
		}
	})
	t.Run("the build line is the first record", func(t *testing.T) {
		defer guard(t)
		build := must(log.Find(gamelog.Query{Msg: `Build: (?P<kind>\w+) (?P<change>\d+)`}))
		if len(build) != 1 || build[0].Line != r14LineBuild {
			t.Fatalf("build hits = %+v", build)
		}
	})
	t.Run("a first line with no prefix is an error", func(t *testing.T) {
		defer guard(t)
		bad := writeLog(t, t.TempDir(), "orphan.log", []string{"no prefix here", r14Lines[0]}, "\n")
		_, err := gamelog.OpenR14(bad)
		var perr *gamelog.ParseError
		if !errors.As(err, &perr) || perr.Line != r14LineBuild || perr.File != bad {
			t.Fatalf("err = %v", err)
		}
	})
}

func TestRotatedFilesAreReadOldestFirst(t *testing.T) {
	defer guard(t)
	t.Parallel()
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	// The process renames a full file to <stem>.<n>.jsonl and goes on writing <stem>.jsonl, so n=1 is the oldest.
	older := writeLog(t, dir, stem+".1.jsonl", []string{hostAttachLine, bootLine}, "\n")
	middle := writeLog(t, dir, stem+".2.jsonl", []string{filterLine}, "\n")
	tenth := writeLog(t, dir, stem+".10.jsonl", []string{crashLine}, "\n")
	live := writeLog(t, dir, stem+".jsonl", []string{structuredLine, runtimeLine}, "\n")
	// A file of another run that shares a prefix of the name is not part of this run.
	writeLog(t, dir, "nevr-2030-01-03T04-00-16.6889.1.jsonl", []string{hostAttachLine}, "\n")
	writeLog(t, dir, "nevr-2030-01-03T04-00-17.001.jsonl", []string{hostAttachLine}, "\n")
	// Each of these names differs from a rotated file of this run by one thing, and holds a record a wrong match would read.
	writeLog(t, dir, stem+".1.jsonl.bak", []string{hostAttachLine}, "\n")                    // text after the suffix
	writeLog(t, dir, "x"+stem+".1.jsonl", []string{hostAttachLine}, "\n")                    // text before the name
	writeLog(t, dir, "nevr-2030-01-03T04-00-16x688.1.jsonl", []string{hostAttachLine}, "\n") // a letter where the stem has a dot
	writeLog(t, dir, stem+".x.jsonl", []string{hostAttachLine}, "\n")                        // a rotation that is not a number
	writeLog(t, dir, stem+".jsonl.1", []string{hostAttachLine}, "\n")
	if err := os.Mkdir(filepath.Join(dir, stem+".3.jsonl"), dirPerm); err != nil { // a directory named like a rotated file
		t.Fatal(err)
	}

	log := must(gamelog.OpenMain(live))
	records := log.Records()
	wantFiles := []string{older, older, middle, tenth, live, live}
	wantLines := []int{1, lineSecond, 1, 1, 1, lineSecond}
	if len(records) != len(wantFiles) {
		t.Fatalf("got %d records, want %d: %+v", len(records), len(wantFiles), records)
	}
	for i, r := range records {
		if r.File != wantFiles[i] || r.Line != wantLines[i] {
			t.Fatalf("record %d is %s:%d, want %s:%d", i, r.File, r.Line, wantFiles[i], wantLines[i])
		}
	}
}

func TestTruncatedLastLineIsReportedNotAnError(t *testing.T) {
	defer guard(t)
	t.Parallel()
	dir := t.TempDir()
	body := strings.Join(mixedLines[:lineCrash], "\n") + "\n" + structuredLine[:len(structuredLine)/halfDivisor]
	path := filepath.Join(dir, "nevr-2030-01-02T03-04-00.100.jsonl")
	if err := os.WriteFile(path, []byte(body), filePerm); err != nil {
		t.Fatal(err)
	}
	log := must(gamelog.OpenMain(path))
	if got := len(log.Records()); got != lineCrash {
		t.Fatalf("got %d records, want the %d whole ones", got, lineCrash)
	}
	problems := log.Problems()
	if len(problems) != 1 || problems[0].Line != lineStructured || problems[0].File != path || !problems[0].Truncated || problems[0].Reason == "" {
		t.Fatalf("problems = %+v", problems)
	}

	t.Run("a complete last line with no newline is a record", func(t *testing.T) {
		defer guard(t)
		whole := filepath.Join(dir, "nevr-2030-01-02T03-04-01.001.jsonl")
		if err := os.WriteFile(whole, []byte(hostAttachLine), filePerm); err != nil {
			t.Fatal(err)
		}
		l := must(gamelog.OpenMain(whole))
		if len(l.Records()) != 1 || len(l.Problems()) != 0 {
			t.Fatalf("records %d, problems %+v", len(l.Records()), l.Problems())
		}
	})
	t.Run("a bad line before the last is an error even when the last is cut", func(t *testing.T) {
		defer guard(t)
		bad := filepath.Join(dir, "nevr-2030-01-02T03-04-02.001.jsonl")
		if err := os.WriteFile(bad, []byte("{not json}\n"+body), filePerm); err != nil {
			t.Fatal(err)
		}
		if _, err := gamelog.OpenMain(bad); err == nil {
			t.Fatal("want an error")
		}
	})
}

func TestNoMatchIsAnEmptyResult(t *testing.T) {
	defer guard(t)
	t.Parallel()
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl", mixedLines, "\n")
	log := must(gamelog.OpenMain(path))
	if got := len(log.Records()); got != len(mixedLines) {
		t.Fatalf("the log holds %d records, want %d: a log that read nothing would pass every case below", got, len(mixedLines))
	}
	for _, q := range []gamelog.Query{
		{Tag: "NEVR.NOSUCH"},
		{Event: "no_such_event"},
		{Msg: "no such message"},
		{Tag: "NEVR.HOST", Event: "crash_record"},
	} {
		hits, err := log.Find(q)
		if err != nil || len(hits) != 0 {
			t.Fatalf("Find(%+v) = %v, %v; want no hits and no error", q, hits, err)
		}
		if raw, err := json.Marshal(hits); err != nil || string(raw) != "[]" {
			t.Fatalf("no hits marshal as %s (%v), want []", raw, err)
		}
	}
}

func TestAMissingOrUnreadableLogIsAnError(t *testing.T) {
	defer guard(t)
	t.Parallel()
	dir := t.TempDir()
	t.Run("missing file", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		_, err := gamelog.OpenMain(filepath.Join(dir, "nevr-absent.jsonl"))
		if !errors.Is(err, os.ErrNotExist) {
			t.Fatalf("err = %v", err)
		}
		_, err = gamelog.OpenR14(filepath.Join(dir, "absent.log"))
		if !errors.Is(err, os.ErrNotExist) {
			t.Fatalf("r14 err = %v", err)
		}
	})
	t.Run("a directory", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		_, err := gamelog.OpenMain(dir)
		var perr *gamelog.ParseError
		if err == nil || errors.As(err, &perr) {
			t.Fatalf("err = %v, want a read error that is not a ParseError", err)
		}
	})
	t.Run("rotated files with no live file", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		d := t.TempDir()
		writeLog(t, d, "nevr-2030-01-03T04-00-16.688.1.jsonl", []string{hostAttachLine}, "\n")
		if _, err := gamelog.OpenMain(filepath.Join(d, "nevr-2030-01-03T04-00-16.688.jsonl")); !errors.Is(err, os.ErrNotExist) {
			t.Fatalf("err = %v", err)
		}
	})
	t.Run("a file the reader may not open", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		if os.Geteuid() == 0 {
			t.Skip("root opens any file; the case needs a user that the mode refuses")
		}
		p := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl", mixedLines, "\n")
		if err := os.Chmod(p, noPerm); err != nil {
			t.Fatal(err)
		}
		if _, err := gamelog.OpenMain(p); !errors.Is(err, os.ErrPermission) {
			t.Fatalf("err = %v", err)
		}
	})
	t.Run("an unreadable rotated file", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		if os.Geteuid() == 0 {
			t.Skip("root opens any file; the case needs a user that the mode refuses")
		}
		d := t.TempDir()
		rotated := writeLog(t, d, "nevr-2030-01-03T04-00-16.688.1.jsonl", []string{hostAttachLine}, "\n")
		live := writeLog(t, d, "nevr-2030-01-03T04-00-16.688.jsonl", []string{bootLine}, "\n")
		if err := os.Chmod(rotated, noPerm); err != nil {
			t.Fatal(err)
		}
		if _, err := gamelog.OpenMain(live); !errors.Is(err, os.ErrPermission) {
			t.Fatalf("err = %v", err)
		}
	})
}

func TestAMalformedLineIsReportedWithItsLineNumber(t *testing.T) {
	defer guard(t)
	t.Parallel()
	const badLine = lineThird
	cases := []struct {
		name   string
		bad    string
		reason string // a word the error must say, so a refusal for another cause is not taken for this one
	}{
		{"not json", `{"ts": "2030-01-02T03:04:06.506Z", "msg": `, "not JSON"},
		{"json that is not an object", `[1,2,3]`, "not an object"},
		{"a blank line", ``, "empty line"},
		{"a bare string", `"x"`, "not an object"},
		{"a level that is not text", `{"level":5,"msg":"[NEVR.TEST] x"}`, `"level"`},
		{"a ts that is not text", `{"ts":1,"msg":"[NEVR.TEST] x"}`, `"ts"`},
		{"an event that is not text", `{"event":{"a":1},"msg":"[NEVR.TEST] x"}`, `"event"`},
		{"a msg that is not text", `{"msg":["[NEVR.TEST] x"]}`, `"msg"`},
		{"a tag that is not text", `{"tag":false,"msg":"[NEVR.TEST] x"}`, `"tag"`},
		{"two objects on one line", hostAttachLine + hostAttachLine, "more than one"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			defer guard(t)
			t.Parallel()
			lines := []string{hostAttachLine, bootLine, c.bad, filterLine}
			path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl", lines, "\n")
			_, err := gamelog.OpenMain(path)
			var perr *gamelog.ParseError
			if !errors.As(err, &perr) {
				t.Fatalf("err = %v, want a ParseError", err)
			}
			if perr.File != path || perr.Line != badLine || !strings.Contains(perr.Reason, c.reason) {
				t.Fatalf("ParseError = %+v, want %s:%d saying %q", perr, path, badLine, c.reason)
			}
			if !strings.Contains(err.Error(), c.reason) {
				t.Fatalf("message %q does not carry the reason %q", err.Error(), c.reason)
			}
			if !strings.Contains(err.Error(), fmt.Sprintf("%s:%d", path, badLine)) {
				t.Fatalf("message %q does not name file:line", err.Error())
			}
		})
	}
	t.Run("the line number is of the file that holds the line", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		d := t.TempDir()
		rotated := writeLog(t, d, "nevr-2030-01-03T04-00-16.688.1.jsonl", []string{hostAttachLine, "{broken"}, "\n")
		live := writeLog(t, d, "nevr-2030-01-03T04-00-16.688.jsonl", []string{bootLine}, "\n")
		_, err := gamelog.OpenMain(live)
		var perr *gamelog.ParseError
		if !errors.As(err, &perr) || perr.File != rotated || perr.Line != lineSecond {
			t.Fatalf("err = %v", err)
		}
	})
}

func TestValueStrAndNum(t *testing.T) {
	defer guard(t)
	t.Parallel()
	lines := []string{
		`{"ts":"2030-01-02T03:05:01.000Z","level":"info","msg":"[NEVR.PERF] frame stats ms=16.5 frames=120 map=mpl_arena_a delta=-3 big=1e3"}`,
		`{"ts":"2030-01-02T03:05:02.000Z","level":"info","msg":"[NEVR.PERF] frame stats ms=oops frames=5 map= opt=(none)"}`,
	}
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl", lines, "\n")
	log := must(gamelog.OpenMain(path))
	first := must(log.Find(gamelog.Query{Tag: "NEVR.PERF", Msg: `ms=(?P<ms>\S+) frames=(?P<frames>\d+)(?: map=(?P<map>\S*))?(?: delta=(?P<delta>\S+))?(?: big=(?P<big>\S+))?`}))
	if len(first) != pair {
		t.Fatalf("got %d hits", len(first))
	}
	h := first[0]

	t.Run("Num reads a decimal with its line", func(t *testing.T) {
		defer guard(t)
		v := must(h.Num("ms"))
		if v.Number == nil || *v.Number != frameMs || v.Text != "16.5" || v.Line != 1 || v.File != path || v.Ts != "2030-01-02T03:05:01.000Z" || v.Name != "ms" {
			t.Fatalf("value = %+v", v)
		}
	})
	t.Run("Num reads an integer, a negative and an exponent", func(t *testing.T) {
		defer guard(t)
		for name, want := range map[string]float64{"frames": frameCount, "delta": frameDelta, "big": frameBig} {
			v := must(h.Num(name))
			if v.Number == nil || *v.Number != want {
				t.Fatalf("%s = %+v, want %v", name, v, want)
			}
		}
	})
	t.Run("Str reads the capture text and sets no number", func(t *testing.T) {
		defer guard(t)
		v := must(h.Str("map"))
		if v.Text != "mpl_arena_a" || v.Number != nil || v.Line != 1 {
			t.Fatalf("value = %+v", v)
		}
	})
	t.Run("a text that is not a number is an error naming the line", func(t *testing.T) {
		defer guard(t)
		_, err := first[1].Num("ms")
		if err == nil || !strings.Contains(err.Error(), fmt.Sprintf("%s:%d", path, lineSecond)) || !strings.Contains(err.Error(), "oops") {
			t.Fatalf("err = %v", err)
		}
	})
	t.Run("a number is decimal and finite", func(t *testing.T) {
		defer guard(t)
		infinite := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-01.001.jsonl",
			[]string{`{"msg":"[NEVR.PERF] a=NaN b=Inf c=-Inf d=0x1p4 e=1_000 f=1e999 g=Infinity h=1.5.2 i=+ j=.5e"}`}, "\n")
		l := must(gamelog.OpenMain(infinite))
		hit := must(l.Find(gamelog.Query{Msg: `a=(?P<a>\S+) b=(?P<b>\S+) c=(?P<c>\S+) d=(?P<d>\S+) e=(?P<e>\S+) f=(?P<f>\S+) g=(?P<g>\S+) h=(?P<h>\S+) i=(?P<i>\S+) j=(?P<j>\S+)`}))[0]
		for _, name := range []string{"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"} {
			if v, err := hit.Num(name); err == nil {
				t.Fatalf("Num(%s) = %+v, want an error", name, v)
			}
		}
	})
	t.Run("the decimal forms", func(t *testing.T) {
		defer guard(t)
		const plusFive, fiveDot, dotFive, upperE, expMinus, expPlus, signedExp = 5, 5, 0.5, 1000, 0.001, 1000, -250
		forms := map[string]float64{"+5": plusFive, "5.": fiveDot, ".5": dotFive, "1E3": upperE, "1e-3": expMinus, "1e+3": expPlus, "-2.5e2": signedExp, "0": 0}
		for text, want := range forms {
			path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-02.001.jsonl", []string{`{"msg":"[NEVR.TEST] n=` + text + `"}`}, "\n")
			hit := must(must(gamelog.OpenMain(path)).Find(gamelog.Query{Msg: `n=(?P<n>\S+)`}))[0]
			v := must(hit.Num("n"))
			if v.Number == nil || *v.Number != want || v.Text != text {
				t.Fatalf("Num(%q) = %+v, want %v", text, v, want)
			}
		}
	})
	t.Run("an empty capture is a string and not a number", func(t *testing.T) {
		defer guard(t)
		v := must(first[1].Str("map"))
		if v.Text != "" {
			t.Fatalf("value = %+v", v)
		}
		if _, err := first[1].Num("map"); err == nil {
			t.Fatal("Num of an empty capture must fail")
		}
	})
	t.Run("a name the pattern does not have is an error", func(t *testing.T) {
		defer guard(t)
		if _, err := h.Str("nope"); err == nil || !strings.Contains(err.Error(), "nope") {
			t.Fatalf("err = %v", err)
		}
		if _, err := h.Num("nope"); err == nil || !strings.Contains(err.Error(), `no capture group named "nope"`) {
			t.Fatalf("err = %v, want one that says the group is missing", err)
		}
	})
	t.Run("a group at the start of the message", func(t *testing.T) {
		defer guard(t)
		hit := must(log.Find(gamelog.Query{Msg: `^(?P<head>\[NEVR.PERF\])`}))[0]
		if v := must(hit.Str("head")); v.Text != "[NEVR.PERF]" {
			t.Fatalf("value = %+v", v)
		}
	})
	t.Run("a group that did not take part is an error", func(t *testing.T) {
		defer guard(t)
		if _, err := first[1].Str("delta"); err == nil || !strings.Contains(err.Error(), "delta") {
			t.Fatalf("err = %v", err)
		}
	})
	t.Run("an empty name is an error", func(t *testing.T) {
		defer guard(t)
		if _, err := h.Str(""); err == nil {
			t.Fatal("want an error")
		}
		if _, err := h.Num(""); err == nil {
			t.Fatal("want an error")
		}
	})
	t.Run("a hit with no message pattern has no captures", func(t *testing.T) {
		defer guard(t)
		all := must(log.Find(gamelog.Query{}))
		if _, err := all[0].Str("ms"); err == nil {
			t.Fatal("want an error")
		}
	})
}

func TestWindowSelectsOnePass(t *testing.T) {
	defer guard(t)
	t.Parallel()
	lines := []string{
		`{"msg":"[NEVR.TEST] pass start id=1"}`,
		`{"msg":"[NEVR.TEST] sample v=10"}`,
		`{"msg":"[NEVR.TEST] sample v=11"}`,
		`{"msg":"[NEVR.TEST] pass end id=1"}`,
		`{"msg":"[NEVR.TEST] sample v=99"}`,
		`{"msg":"[NEVR.TEST] pass start id=2"}`,
		`{"msg":"[NEVR.TEST] sample v=20"}`,
		`{"msg":"[NEVR.TEST] pass end id=2"}`,
	}
	const (
		firstStart, firstEnd, secondStart, secondEnd = 1, 4, 6, 8
		stray                                        = 5
	)
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl", lines, "\n")
	log := must(gamelog.OpenMain(path))
	starts := must(log.Find(gamelog.Query{Msg: `pass start id=(?P<id>\d+)`}))
	ends := must(log.Find(gamelog.Query{Msg: `pass end id=(?P<id>\d+)`}))
	if len(starts) != pair || len(ends) != pair || starts[0].Line != firstStart || ends[1].Line != secondEnd {
		t.Fatalf("starts %+v ends %+v", starts, ends)
	}

	sampleValues := func(t *testing.T, w *gamelog.Log) []float64 {
		t.Helper()
		var out []float64
		for _, h := range must(w.Find(gamelog.Query{Msg: `sample v=(?P<v>\d+)`})) {
			out = append(out, *must(h.Num("v")).Number)
		}
		return out
	}
	t.Run("the first pass", func(t *testing.T) {
		defer guard(t)
		w := must(log.Window(starts[0], ends[0]))
		if got := sampleValues(t, w); len(got) != passSamples || got[0] != sampleFirst || got[1] != sampleLast {
			t.Fatalf("values = %v", got)
		}
	})
	t.Run("the second pass", func(t *testing.T) {
		defer guard(t)
		w := must(log.Window(starts[1], ends[1]))
		if got := sampleValues(t, w); len(got) != 1 || got[0] != sampleOther {
			t.Fatalf("values = %v", got)
		}
	})
	t.Run("the ends are not in the window", func(t *testing.T) {
		defer guard(t)
		w := must(log.Window(starts[0], ends[0]))
		if got := len(w.Records()); got != firstEnd-firstStart-1 {
			t.Fatalf("window holds %d records, want %d", got, firstEnd-firstStart-1)
		}
		if got := must(w.Find(gamelog.Query{Msg: `pass (start|end)`})); len(got) != 0 {
			t.Fatalf("an end is inside the window: %+v", got)
		}
	})
	t.Run("a window's hits keep the line numbers of the file", func(t *testing.T) {
		defer guard(t)
		w := must(log.Window(starts[1], ends[1]))
		got := must(w.Find(gamelog.Query{Msg: `sample v=(?P<v>\d+)`}))
		if len(got) != 1 || got[0].Line != secondStart+1 || got[0].File != path {
			t.Fatalf("hits = %+v", got)
		}
	})
	t.Run("a window of a window", func(t *testing.T) {
		defer guard(t)
		outer := must(log.Window(starts[0], ends[1]))
		innerStart := must(outer.Find(gamelog.Query{Msg: `pass end id=1`}))
		innerEnd := must(outer.Find(gamelog.Query{Msg: `sample v=20`}))
		if len(innerStart) != 1 || len(innerEnd) != 1 {
			t.Fatalf("outer hits %+v %+v", innerStart, innerEnd)
		}
		inner := must(outer.Window(innerStart[0], innerEnd[0]))
		got := must(inner.Find(gamelog.Query{Msg: `sample v=(?P<v>\d+)`}))
		if len(got) != 1 || got[0].Line != stray || *must(got[0].Num("v")).Number != sampleStray {
			t.Fatalf("inner hits = %+v", got)
		}
	})
	t.Run("an empty window is not an error", func(t *testing.T) {
		defer guard(t)
		all := must(log.Find(gamelog.Query{}))
		w := must(log.Window(all[0], all[1]))
		if len(w.Records()) != 0 {
			t.Fatalf("records = %+v", w.Records())
		}
	})
	t.Run("the end before the start is an error", func(t *testing.T) {
		defer guard(t)
		if _, err := log.Window(ends[0], starts[0]); err == nil {
			t.Fatal("want an error")
		}
		if _, err := log.Window(starts[0], starts[0]); err == nil {
			t.Fatal("a window from a hit to itself must be an error")
		}
	})
	t.Run("a hit of another log is an error", func(t *testing.T) {
		defer guard(t)
		other := must(gamelog.OpenMain(path))
		foreign := must(other.Find(gamelog.Query{Msg: `pass end id=1`}))
		if _, err := log.Window(starts[0], foreign[0]); err == nil {
			t.Fatal("want an error for a hit of another Log")
		}
		if _, err := log.Window(foreign[0], ends[0]); err == nil {
			t.Fatal("want an error for a start hit of another Log")
		}
		if _, err := log.Window(gamelog.Hit{}, ends[0]); err == nil {
			t.Fatal("want an error for a zero hit")
		}
	})
}

func TestHitJSONCarriesFileAndLinePerValue(t *testing.T) {
	defer guard(t)
	t.Parallel()
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl",
		[]string{hostAttachLine, `{"ts":"2030-01-02T03:05:01.000Z","level":"warn","event":"frame_stats","msg":"[NEVR.PERF] frame stats ms=16.5 map=mpl_arena_a"}`}, "\n")
	log := must(gamelog.OpenMain(path))
	hits := must(log.Find(gamelog.Query{Tag: "NEVR.PERF", Msg: `(?P<optional>zzz)?(\d+)? ms=(?P<ms>\S+) map=(?P<map>\S+)`}))
	raw, err := json.Marshal(hits)
	if err != nil {
		t.Fatal(err)
	}
	var decoded []struct {
		File     string `json:"file"`
		Line     int    `json:"line"`
		Ts       string `json:"ts"`
		Format   string `json:"format"`
		Tag      string `json:"tag"`
		Event    string `json:"event"`
		Level    string `json:"level"`
		Msg      string `json:"msg"`
		Captures map[string]struct {
			Name   string   `json:"name"`
			Text   string   `json:"text"`
			Number *float64 `json:"number"`
			File   string   `json:"file"`
			Line   int      `json:"line"`
			Ts     string   `json:"ts"`
		} `json:"captures"`
	}
	if err := json.Unmarshal(raw, &decoded); err != nil {
		t.Fatalf("%v: %s", err, raw)
	}
	if len(decoded) != 1 || decoded[0].File != path || decoded[0].Line != lineSecond || decoded[0].Tag != "NEVR.PERF" || decoded[0].Level != "warn" || decoded[0].Event != "frame_stats" || decoded[0].Format != "jsonl" || decoded[0].Ts != "2030-01-02T03:05:01.000Z" || decoded[0].Msg != "[NEVR.PERF] frame stats ms=16.5 map=mpl_arena_a" {
		t.Fatalf("decoded = %+v (%s)", decoded, raw)
	}
	ms, mp := decoded[0].Captures["ms"], decoded[0].Captures["map"]
	if ms.Number == nil || *ms.Number != frameMs || ms.File != path || ms.Line != lineSecond || ms.Text != "16.5" || ms.Name != "ms" || ms.Ts != "2030-01-02T03:05:01.000Z" {
		t.Fatalf("ms = %+v", ms)
	}
	if mp.Number != nil || mp.Text != "mpl_arena_a" || mp.File != path || mp.Line != lineSecond {
		t.Fatalf("map = %+v", mp)
	}
	if len(decoded[0].Captures) != pair {
		t.Fatalf("captures = %+v, want only the two named groups that took part", decoded[0].Captures)
	}
	var generic []struct {
		Captures map[string]map[string]any `json:"captures"`
	}
	if err := json.Unmarshal(raw, &generic); err != nil {
		t.Fatal(err)
	}
	if _, has := generic[0].Captures["map"]["number"]; has {
		t.Fatalf("a capture that is not a number carries a number key: %v", generic[0].Captures["map"])
	}
	if _, has := generic[0].Captures["ms"]["number"]; !has {
		t.Fatalf("a numeric capture has no number key: %v", generic[0].Captures["ms"])
	}
	bare := must(log.Find(gamelog.Query{Tag: "NEVR.PERF"}))
	if raw, err := json.Marshal(bare[0]); err != nil || !strings.Contains(string(raw), `"captures":{}`) {
		t.Fatalf("a hit with no pattern marshals as %s (%v), want an empty captures object", raw, err)
	}
}

func TestLongAndCRLFLines(t *testing.T) {
	defer guard(t)
	t.Parallel()
	t.Run("a line longer than a scanner token", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		long := `{"msg":"[NEVR.TEST] blob ` + strings.Repeat("x", longLineBytes) + ` end"}`
		path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl", []string{hostAttachLine, long, bootLine}, "\n")
		log := must(gamelog.OpenMain(path))
		if got := len(log.Records()); got != nRecords {
			t.Fatalf("got %d records", got)
		}
		if hit := must(log.Find(gamelog.Query{Msg: `blob x+ end`})); len(hit) != 1 || hit[0].Line != lineSecond {
			t.Fatalf("hits = %+v", hit)
		}
	})
	t.Run("the same in a game text log", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		long := "[01-02-2030] [03:04:28]: [NSUSER] sent profile update: " + strings.Repeat("9", longLineBytes)
		path := writeLog(t, t.TempDir(), "r14.log", []string{r14Lines[0], long, r14Lines[1]}, "\n")
		log := must(gamelog.OpenR14(path))
		if got := len(log.Records()); got != nRecords {
			t.Fatalf("got %d records", got)
		}
	})
	t.Run("CRLF endings do not reach a message or a parse", func(t *testing.T) {
		defer guard(t)
		t.Parallel()
		path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl", mixedLines, "\r\n")
		log := must(gamelog.OpenMain(path))
		if got := len(log.Records()); got != len(mixedLines) {
			t.Fatalf("got %d records", got)
		}
		r14 := writeLog(t, t.TempDir(), "r14.log", r14Lines[:r14LineLoginID], "\r\n")
		got := must(must(gamelog.OpenR14(r14)).Find(gamelog.Query{Tag: "SYSNET"}))
		if len(got) != 1 || strings.Contains(got[0].Msg, "\r") {
			t.Fatalf("hits = %+v", got)
		}
	})
}

func TestAnInvalidPatternIsAnError(t *testing.T) {
	defer guard(t)
	t.Parallel()
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-00.001.jsonl", mixedLines, "\n")
	log := must(gamelog.OpenMain(path))
	if _, err := log.Find(gamelog.Query{Msg: `(unclosed`}); err == nil {
		t.Fatal("want an error")
	}
}

func TestReadingChangesNothing(t *testing.T) {
	defer guard(t)
	t.Parallel()
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	writeLog(t, dir, stem+".1.jsonl", []string{hostAttachLine}, "\n")
	live := writeLog(t, dir, stem+".jsonl", []string{bootLine}, "\n")
	r14 := writeLog(t, dir, "r14.log", r14Lines, "\n")
	// A reader that opened a file for writing would be refused here.
	for _, p := range []string{live, r14, filepath.Join(dir, stem+".1.jsonl")} {
		if err := os.Chmod(p, readOnlyPerm); err != nil {
			t.Fatal(err)
		}
	}
	snapshot := func() []string {
		entries := must(os.ReadDir(dir))
		var out []string
		for _, e := range entries {
			info := must(e.Info())
			out = append(out, fmt.Sprintf("%s|%s|%s|%d", e.Name(), info.ModTime(), info.Mode(), info.Size()))
		}
		return out
	}
	before := snapshot()
	log := must(gamelog.OpenMain(live))
	if got := len(must(log.Find(gamelog.Query{}))); got != pair {
		t.Fatalf("read %d records, want %d", got, pair)
	}
	if got := len(must(gamelog.OpenR14(r14)).Records()); got != len(r14Lines)-1 {
		t.Fatalf("read %d r14 records", got)
	}
	after := snapshot()
	if strings.Join(before, "\n") != strings.Join(after, "\n") {
		t.Fatalf("the directory changed:\nbefore %v\nafter  %v", before, after)
	}
}

func TestTagOfARecord(t *testing.T) {
	t.Parallel()
	defer guard(t)
	cases := []struct{ record, tag string }{
		{`{"msg":"[SYSNET] up"}`, "SYSNET"},
		{`{"msg":"[x] up"}`, "x"},
		{`{"msg":"[server_timing] up"}`, "server_timing"},
		{`{"msg":"[r-14.x9] up"}`, "r-14.x9"},
		{`{"msg":"[9lives] up"}`, ""},
		{`{"msg":"[two words] up"}`, ""},
		{`{"msg":"[] up"}`, ""},
		{`{"msg":"no bracket [NEVR.PATCH] later"}`, ""},
		{`{"msg":" [NEVR.PATCH] after a space"}`, ""},
		{`{"msg":"[NEVR.PATCH] up","tag":"NEVR.WS"}`, "NEVR.WS"},
		{`{"msg":"[NEVR.PATCH] up","tag":""}`, "NEVR.PATCH"},
		{`{"event":"x"}`, ""},
	}
	var lines []string
	for _, c := range cases {
		lines = append(lines, c.record)
	}
	log := must(gamelog.OpenMain(writeLog(t, t.TempDir(), "nevr-2030-01-02T03-05-03.001.jsonl", lines, "\n")))
	records := log.Records()
	if len(records) != len(cases) {
		t.Fatalf("got %d records", len(records))
	}
	for i, c := range cases {
		if records[i].Tag != c.tag {
			t.Errorf("%s: tag %q, want %q", c.record, records[i].Tag, c.tag)
		}
	}
}

func TestAGameLogLineThatLooksLikeAPrefixButIsNotOneContinues(t *testing.T) {
	t.Parallel()
	defer guard(t)
	lines := []string{
		r14Lines[0],
		"[1-2-2026] [1:2:3]: short fields",
		"[01-02-2030] [03:04:27] missing colon",
		"[01-02-2030][03:04:27]: missing space",
		"[01-02-2030] [3:04:05]: one digit hour",
		"[1-02-2030] [03:04:27]: one digit month",
		"[01-02-20300] [03:04:27]: five digit year",
		"[01-02-2030] [03:04:27]:no space after the colon",
		" [01-02-2030] [03:04:27]: leading space",
		"[01-02-2030] [03:04:27]: [NEVR.TEST] the next record",
	}
	log := must(gamelog.OpenR14(writeLog(t, t.TempDir(), "r14.log", lines, "\n")))
	records := log.Records()
	if len(records) != pair || records[1].Line != len(lines) || records[1].Tag != "NEVR.TEST" {
		t.Fatalf("records = %+v", records)
	}
	if !strings.Contains(records[0].Msg, "short fields") || !strings.Contains(records[0].Msg, "leading space") {
		t.Fatalf("the first record's message = %q", records[0].Msg)
	}
}

func TestAMainLogNameWithoutTheJSONLSuffixIsOneFile(t *testing.T) {
	t.Parallel()
	defer guard(t)
	dir := t.TempDir()
	live := writeLog(t, dir, "run.log", []string{hostAttachLine, bootLine}, "\n")
	writeLog(t, dir, "run.log.1.jsonl", []string{hostAttachLine}, "\n")
	log := must(gamelog.OpenMain(live))
	if got := len(log.Records()); got != pair {
		t.Fatalf("got %d records, want the two of the one file", got)
	}
}

func TestARotationNumberThatDoesNotFitIsAnError(t *testing.T) {
	t.Parallel()
	defer guard(t)
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	writeLog(t, dir, stem+".99999999999999999999999.jsonl", []string{hostAttachLine}, "\n")
	live := writeLog(t, dir, stem+".jsonl", []string{bootLine}, "\n")
	if _, err := gamelog.OpenMain(live); err == nil {
		t.Fatal("want an error")
	}
}

func TestADirectoryThatCannotBeListedIsAnError(t *testing.T) {
	t.Parallel()
	defer guard(t)
	if os.Geteuid() == 0 {
		t.Skip("root lists any directory; the case needs a user that the mode refuses")
	}
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	writeLog(t, dir, stem+".1.jsonl", []string{hostAttachLine}, "\n")
	live := writeLog(t, dir, stem+".jsonl", []string{bootLine}, "\n")
	if err := os.Chmod(dir, noListPerm); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		if err := os.Chmod(dir, dirPerm); err != nil {
			t.Error(err)
		}
	})
	// The live file opens by name, so a reader that gave up listing would return the live file alone and lose the rotated one.
	if _, err := gamelog.OpenMain(live); !errors.Is(err, os.ErrPermission) {
		t.Fatalf("err = %v, want a permission error from listing the directory", err)
	}
}

func TestAGameLogRecordWithNoTextOrWithTrailingSpaces(t *testing.T) {
	t.Parallel()
	defer guard(t)
	const spaced = "[NEVR.TEST] ends with spaces   "
	lines := []string{
		r14Lines[0],
		"[01-02-2030] [03:04:05]: ",
		"[01-02-2030] [03:04:06]: " + spaced,
		"",
	}
	log := must(gamelog.OpenR14(writeLog(t, t.TempDir(), "r14.log", lines, "\n")))
	records := log.Records()
	if len(records) != len(lines)-1 {
		t.Fatalf("got %d records, want the three prefixed lines", len(records))
	}
	if records[1].Msg != "" || records[1].Line != lineSecond {
		t.Fatalf("the empty record = %+v", records[1])
	}
	if want := spaced + "\n"; records[recordSpaced].Msg != want {
		t.Fatalf("message = %q, want %q (trailing spaces kept, the blank line after it a continuation)", records[recordSpaced].Msg, want)
	}
}

func TestATruncatedLastLineOfARotatedFileIsReportedWithThatFile(t *testing.T) {
	t.Parallel()
	defer guard(t)
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	rotated := filepath.Join(dir, stem+".1.jsonl")
	if err := os.WriteFile(rotated, []byte(hostAttachLine+"\n"+bootLine[:len(bootLine)/halfDivisor]), filePerm); err != nil {
		t.Fatal(err)
	}
	live := writeLog(t, dir, stem+".jsonl", []string{filterLine}, "\n")
	log := must(gamelog.OpenMain(live))
	problems := log.Problems()
	if len(problems) != 1 || problems[0].File != rotated || problems[0].Line != lineSecond || !problems[0].Truncated {
		t.Fatalf("problems = %+v", problems)
	}
	if got := len(log.Records()); got != pair {
		t.Fatalf("got %d records, want the whole line of the rotated file and the live one", got)
	}
}

func TestABlankLineAtTheEndOfAMainLogIsAnError(t *testing.T) {
	t.Parallel()
	defer guard(t)
	path := writeLog(t, t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl", []string{hostAttachLine, ""}, "\n")
	_, err := gamelog.OpenMain(path)
	var perr *gamelog.ParseError
	if !errors.As(err, &perr) || perr.Line != lineSecond || !strings.Contains(perr.Reason, "empty line") {
		t.Fatalf("err = %v", err)
	}
}

// This case changes the working directory, which the testing package refuses in a parallel test.
func TestABareLiveNameIsReadFromTheWorkingDirectory(t *testing.T) {
	defer guard(t)
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	writeLog(t, dir, stem+".1.jsonl", []string{hostAttachLine}, "\n")
	writeLog(t, dir, stem+".jsonl", []string{bootLine}, "\n")
	t.Chdir(dir)
	log := must(gamelog.OpenMain(stem + ".jsonl"))
	if got := len(log.Records()); got != pair {
		t.Fatalf("got %d records, want the rotated file and the live file", got)
	}
}

func TestARotationNumberOfSeventeenDigitsIsDecimal(t *testing.T) {
	t.Parallel()
	defer guard(t)
	dir := t.TempDir()
	const stem = "nevr-2030-01-03T04-00-16.688"
	// 10^16 fits a uint64 as a decimal number and overflows it as a hexadecimal one.
	huge := writeLog(t, dir, stem+".10000000000000000.jsonl", []string{bootLine}, "\n")
	first := writeLog(t, dir, stem+".1.jsonl", []string{hostAttachLine}, "\n")
	live := writeLog(t, dir, stem+".jsonl", []string{filterLine}, "\n")
	records := must(gamelog.OpenMain(live)).Records()
	if len(records) != nRecords || records[0].File != first || records[1].File != huge || records[nRecords-1].File != live {
		t.Fatalf("records = %+v", records)
	}
}

func TestAGameLogHitMarshalsItsFormat(t *testing.T) {
	t.Parallel()
	defer guard(t)
	log := must(gamelog.OpenR14(writeLog(t, t.TempDir(), "r14.log", r14Lines, "\n")))
	raw, err := json.Marshal(must(log.Find(gamelog.Query{Tag: "SYSNET"})))
	if err != nil || !strings.Contains(string(raw), `"format":"r14"`) {
		t.Fatalf("hit JSON = %s (%v), want the format r14", raw, err)
	}
}

func TestAWindowCarriesNoProblems(t *testing.T) {
	t.Parallel()
	defer guard(t)
	body := strings.Join(mixedLines[:lineCrash], "\n") + "\n" + structuredLine[:len(structuredLine)/halfDivisor]
	path := filepath.Join(t.TempDir(), "nevr-2030-01-02T03-04-00.100.jsonl")
	if err := os.WriteFile(path, []byte(body), filePerm); err != nil {
		t.Fatal(err)
	}
	log := must(gamelog.OpenMain(path))
	if len(log.Problems()) != 1 {
		t.Fatalf("the log has %d problems, want the truncated line", len(log.Problems()))
	}
	hits := must(log.Find(gamelog.Query{}))
	window := must(log.Window(hits[0], hits[len(hits)-1]))
	if len(window.Problems()) != 0 || len(window.Records()) != len(hits)-nHostsAround {
		t.Fatalf("window: %d problems, %d records", len(window.Problems()), len(window.Records()))
	}
}
