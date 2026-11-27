package gameharness

import (
	"crypto/sha256"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
)

// Fixtures of the result document.
const (
	buildLiteralText   = "NEVR-BUILD 6.20.0 0123456789abcdef0123456789abcdef01234567"
	twoEvents          = 2
	secondPass         = 2
	fixtureYear        = 2030
	fixtureHour        = 3
	fixtureDay         = 2
	fixtureMinute      = 4
	fixtureSecond      = 5
	fixtureEndMinute   = 5
	handHeight         = 1.25
	fixtureOffsetHours = 5
	secondsPerHour     = 3600
	nameLimit          = 64
	fixtureEndHour     = 4
	wrongHeight        = 9.0
)

func dll(t *testing.T, body string) string {
	t.Helper()
	p := filepath.Join(t.TempDir(), "nevr-runtime.dll")
	write(t, p, body, testFileMode)
	return p
}

func TestReadBuildReadsTheLiteralAndTheShaOfTheFile(t *testing.T) {
	body := "MZ\x00\x00some bytes " + buildLiteralText + "\x00 more NEVR-HOST-BUILD dev\x00"
	b, err := ReadBuild(dll(t, body))
	if err != nil {
		t.Fatal(err)
	}
	sum := sha256.Sum256([]byte(body))
	if b.Literal != buildLiteralText || b.SHA256 != fmt.Sprintf("%x", sum) {
		t.Fatalf("build = %+v", b)
	}
}

func TestReadBuildRefusesNoLiteralTwoLiteralsAndAnUnboundedOne(t *testing.T) {
	for name, body := range map[string]string{
		"none":      "MZ no identity here\x00",
		"two":       buildLiteralText + "\x00 and " + buildLiteralText + "\x00",
		"unbounded": "MZ " + buildLiteralText,
	} {
		if b, err := ReadBuild(dll(t, body)); err == nil {
			t.Errorf("%s: read %+v", name, b)
		}
	}
	if _, err := ReadBuild(filepath.Join(t.TempDir(), "missing.dll")); err == nil {
		t.Error("a missing file was read")
	}
}

func meta() Meta {
	return Meta{Scenario: "invite", Build: Build{Literal: buildLiteralText, SHA256: "ab", Path: "/x"}, User: "nevr-build",
		Start: time.Date(fixtureYear, 1, fixtureDay, fixtureHour, fixtureMinute, fixtureSecond, 0, time.UTC), End: time.Date(fixtureYear, 1, fixtureDay, fixtureHour, fixtureEndMinute, fixtureSecond, 0, time.UTC)}
}

func TestADocumentIsGreenOnlyWhenTheLifecycleAndEveryPassAre(t *testing.T) {
	green := Result{Verdict: VerdictGreen}
	ok := PassRecord{Index: 1, Checks: []harness.Check{{Name: "a", OK: true}}}
	bad := PassRecord{Index: secondPass, Checks: []harness.Check{{Name: "a", OK: false}}}
	unread := PassRecord{Index: secondPass, Error: "no record in the pass"}
	for name, c := range map[string]struct {
		res    Result
		passes []PassRecord
		want   string
		step   string
	}{
		"green":            {green, []PassRecord{ok}, VerdictGreen, ""},
		"no passes":        {green, nil, VerdictGreen, ""},
		"a mismatch":       {green, []PassRecord{ok, bad}, VerdictRed, "pass 2"},
		"an unread pass":   {green, []PassRecord{unread}, VerdictRed, "pass 2"},
		"a red lifecycle":  {Result{Verdict: VerdictRed, FailedStep: "prefix"}, []PassRecord{ok}, VerdictRed, "prefix"},
		"lifecycle first":  {Result{Verdict: VerdictRed, FailedStep: "copy"}, []PassRecord{bad}, VerdictRed, "copy"},
		"first red pass":   {green, []PassRecord{bad, unread}, VerdictRed, "pass 2"},
		"red keeps a name": {Result{Verdict: VerdictRed}, []PassRecord{bad}, VerdictRed, "pass 2"},
	} {
		doc, err := NewDocument(meta(), c.res, c.passes)
		if err != nil || doc.Verdict != c.want || doc.FailedStep != c.step {
			t.Errorf("%s: verdict %q step %q err %v, want %q %q", name, doc.Verdict, doc.FailedStep, err, c.want, c.step)
		}
	}
}

func TestADocumentNeedsAPlainScenarioName(t *testing.T) {
	m := meta()
	m.Scenario = "../x"
	if _, err := NewDocument(m, Result{}, nil); err == nil {
		t.Error("a path was taken as a scenario name")
	}
	if _, err := RunDirName(time.Now(), ""); err == nil {
		t.Error("an empty scenario name was taken")
	}
}

func TestWriteResultMakesOneParsableFileUnderTheRunDirectoryAndNeverOverwrites(t *testing.T) {
	work := t.TempDir()
	m := meta()
	doc, err := NewDocument(m, Result{Verdict: VerdictGreen, CopyPath: "/c", Steps: []StepResult{{Name: "source", OK: true}}}, []PassRecord{
		{Index: 1, Checks: []harness.Check{{Name: "hand", Value: gamelog.Value{Name: "height", Text: "1.25", File: "nevr-1.jsonl", Line: lineOfHand}, OK: true}}},
	})
	if err != nil {
		t.Fatal(err)
	}
	path, err := WriteResult(work, doc, m.Start)
	if err != nil {
		t.Fatal(err)
	}
	if want := filepath.Join(work, "game-harness/runs/20300102T030405Z-invite/result.json"); path != want {
		t.Fatalf("path = %q, want %q", path, want)
	}
	raw, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var got map[string]any
	if err := json.Unmarshal(raw, &got); err != nil {
		t.Fatalf("the result does not parse: %v\n%s", err, raw)
	}
	for _, k := range []string{"scenario", "build", "user", "start", "end", "verdict", "copy_path", "steps", "passes", "holding"} {
		if _, ok := got[k]; !ok {
			t.Errorf("the result has no %q key", k)
		}
	}
	if got["start"] != "2030-01-02T03:04:05.000Z" || got["user"] != "nevr-build" {
		t.Errorf("start %v user %v", got["start"], got["user"])
	}
	pass := got["passes"].([]any)[0].(map[string]any)["checks"].([]any)[0].(map[string]any)
	val := pass["value"].(map[string]any)
	if val["file"] != "nevr-1.jsonl" || val["line"] != float64(lineOfHand) || val["text"] != "1.25" {
		t.Errorf("the value lost where it came from: %v", val)
	}
	if info, _ := os.Stat(path); info.Mode().Perm() != resultFileMode {
		t.Errorf("mode %v", info.Mode().Perm())
	}
	if _, err := WriteResult(work, doc, m.Start); err == nil {
		t.Error("a second result was written over the first")
	}
}

func TestWriteResultInRefusesAScenarioThatIsAPath(t *testing.T) {
	if _, err := WriteResultIn(t.TempDir(), Document{Scenario: "../x"}); err == nil || !strings.Contains(err.Error(), "scenario") {
		t.Fatalf("err %v", err)
	}
}

func TestWriteResultRefusesAScenarioThatIsAPath(t *testing.T) {
	doc := Document{Scenario: "../escape"}
	if _, err := WriteResult(t.TempDir(), doc, time.Now()); err == nil || !strings.Contains(err.Error(), "scenario") {
		t.Fatalf("err = %v", err)
	}
}

// The log a pass reads from: the harness package's own fixture lines.
const (
	lineStart  = `{"schema":1,"ts":"2030-01-02T03:04:05.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"pass_start","msg":"pass 1 starts"}`
	lineHand   = `{"schema":1,"ts":"2030-01-02T03:04:06.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"hand_raised","msg":"hand raised height=1.25"}`
	lineEnd    = `{"schema":1,"ts":"2030-01-02T03:04:07.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"pass_end","msg":"pass 1 ends"}`
	lineOfHand = 2
)

func windowOf(t *testing.T, lines ...string) *gamelog.Log {
	t.Helper()
	path := filepath.Join(t.TempDir(), "nevr-20300102T030405Z.jsonl")
	write(t, path, strings.Join(lines, "\n")+"\n", testFileMode)
	log, err := gamelog.OpenMain(path)
	if err != nil {
		t.Fatal(err)
	}
	starts, _ := log.Find(gamelog.Query{Tag: "NEVR.SCENARIO", Event: "pass_start"})
	ends, _ := log.Find(gamelog.Query{Tag: "NEVR.SCENARIO", Event: "pass_end"})
	w, err := log.Window(starts[0], ends[0])
	if err != nil {
		t.Fatal(err)
	}
	return w
}

var handExpect = func(want float64) []harness.Expect {
	return []harness.Expect{{Name: "hand", Query: gamelog.Query{Tag: "NEVR.SCENARIO", Event: "hand_raised", Msg: `height=(?P<h>[0-9.]+)`}, Capture: "h", Want: &want}}
}

func TestAPassRecordCarriesTheValueAndTheLineItCameFrom(t *testing.T) {
	p := ReadPassRecord(1, windowOf(t, lineStart, lineHand, lineEnd), handExpect(handHeight))
	if p.Failed() || len(p.Checks) != 1 || p.Checks[0].Value.Line != lineOfHand || p.Checks[0].Value.Text != "1.25" {
		t.Fatalf("%+v", p)
	}
}

func TestAPassThatReadsAWrongValueOrNoValueIsRed(t *testing.T) {
	wrong := ReadPassRecord(1, windowOf(t, lineStart, lineHand, lineEnd), handExpect(wrongHeight))
	if !wrong.Failed() || wrong.Error != "" {
		t.Errorf("wrong value: %+v", wrong)
	}
	none := ReadPassRecord(secondPass, windowOf(t, lineStart, lineEnd), handExpect(handHeight))
	if !none.Failed() || none.Error == "" || none.Index != secondPass {
		t.Errorf("no record: %+v", none)
	}
}

func TestTheRunDirectoryIsNamedByTheUTCStampWhateverZoneTheStartIsIn(t *testing.T) {
	zone := time.FixedZone("far", fixtureOffsetHours*secondsPerHour)
	start := time.Date(fixtureYear, 1, fixtureDay, fixtureHour+fixtureOffsetHours, fixtureMinute, fixtureSecond, 0, zone)
	got, err := RunDirName(start, "invite")
	if err != nil || got != "20300102T030405Z-invite" {
		t.Fatalf("RunDirName = %q, %v", got, err)
	}
	doc, err := NewDocument(Meta{Scenario: "invite", Start: start, End: start}, Result{}, nil)
	if err != nil || doc.Start != "2030-01-02T03:04:05.000Z" || doc.End != "2030-01-02T03:04:05.000Z" {
		t.Fatalf("start = %q, end = %q, %v", doc.Start, doc.End, err)
	}
}

func TestAScenarioNameMayBeSixtyFourCharactersAndNoMore(t *testing.T) {
	m := meta()
	m.Scenario = strings.Repeat("a", nameLimit)
	if _, err := NewDocument(m, Result{}, nil); err != nil {
		t.Errorf("%d characters refused: %v", nameLimit, err)
	}
	m.Scenario = strings.Repeat("a", nameLimit+1)
	if _, err := NewDocument(m, Result{}, nil); err == nil {
		t.Errorf("%d characters taken", nameLimit+1)
	}
}

func TestTheDocumentCarriesTheEndTimeAsGiven(t *testing.T) {
	m := meta()
	m.End = m.Start.Add(time.Duration(fixtureEndHour) * time.Hour)
	doc, err := NewDocument(m, Result{}, nil)
	if err != nil || doc.End != "2030-01-02T07:04:05.000Z" || doc.Start != "2030-01-02T03:04:05.000Z" {
		t.Fatalf("start %q end %q, %v", doc.Start, doc.End, err)
	}
}

func TestAResultIsNeverWrittenInADirectoryThatIsAlreadyThere(t *testing.T) {
	work := t.TempDir()
	m := meta()
	doc, _ := NewDocument(m, Result{Verdict: VerdictGreen}, nil)
	if _, err := WriteResult(work, doc, m.Start); err != nil {
		t.Fatal(err)
	}
	if _, err := WriteResult(work, doc, m.Start); err == nil || !strings.Contains(err.Error(), "run directory") {
		t.Fatalf("a second run of the same scenario in the same second: %v", err)
	}
	other := t.TempDir()
	elsewhere := t.TempDir()
	dir, _ := RunDirName(m.Start, m.Scenario)
	if err := os.MkdirAll(RunsDir(other), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(elsewhere, filepath.Join(RunsDir(other), dir)); err != nil {
		t.Fatal(err)
	}
	if _, err := WriteResult(other, doc, m.Start); err == nil {
		t.Fatal("a result was written through a link standing at the run directory")
	}
	if entries, _ := os.ReadDir(elsewhere); len(entries) != 0 {
		t.Errorf("the link's target received %d entries", len(entries))
	}
}

func TestAPassRecordCarriesTheRecordsMessage(t *testing.T) {
	p := ReadPassRecord(1, windowOf(t, lineStart, lineHand, lineEnd), handExpect(handHeight))
	if len(p.Checks) != 1 || p.Checks[0].Record != "hand raised height=1.25" {
		t.Fatalf("%+v", p.Checks)
	}
	raw, _ := json.Marshal(p)
	if !strings.Contains(string(raw), `"record":"hand raised height=1.25"`) {
		t.Errorf("the JSON lacks the record: %s", raw)
	}
}

func TestReadBuildRefusesALiteralThatIsNotUTF8(t *testing.T) {
	if _, err := ReadBuild(dll(t, "MZ NEVR-BUILD 6.20.0 \xff\xfe\x00")); err == nil {
		t.Fatal("a literal that is not UTF-8 was taken")
	}
}

// The config a run was given is recorded by its path and sha256, never its contents (#2875, the -config flag).
func TestTheDocumentRecordsTheConfigPathAndShaNotItsContents(t *testing.T) {
	m := meta()
	m.Config = &ConfigRecord{Path: "/x/veil-off.yaml", SHA256: "ab"}
	doc, err := NewDocument(m, Result{Verdict: VerdictGreen}, nil)
	if err != nil {
		t.Fatal(err)
	}
	body, err := json.Marshal(doc)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(body), `"config":{"path":"/x/veil-off.yaml","sha256":"ab"}`) {
		t.Fatalf("the document does not record the config: %s", body)
	}
}

func TestTheDocumentHasNoConfigKeyWithoutOne(t *testing.T) {
	doc, err := NewDocument(meta(), Result{Verdict: VerdictGreen}, nil)
	if err != nil {
		t.Fatal(err)
	}
	body, err := json.Marshal(doc)
	if err != nil {
		t.Fatal(err)
	}
	if strings.Contains(string(body), `"config"`) {
		t.Fatalf("a document without a config has a config key: %s", body)
	}
}
