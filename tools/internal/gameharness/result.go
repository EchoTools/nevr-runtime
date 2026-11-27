package gameharness

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"time"
	"unicode/utf8"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
)

// What the result document and its place are made of (ADR 0052 decision 3).
const (
	resultName     = "result.json"
	harnessDirName = "game-harness"
	runsDirName    = "runs"
	stateDirName   = "state"
	recordTool     = "game-harness"
	stampLayout    = "20060102T150405Z"
	timeLayout     = "2006-01-02T15:04:05.000Z"
	buildPrefix    = "NEVR-BUILD "
	resultDirMode  = 0o755
	resultFileMode = 0o644
)

var (
	scenarioName = regexp.MustCompile(`^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$`)
	// buildLiteral is the identity literal of a runtime DLL: "NEVR-BUILD <text>" bounded by a NUL on the right.
	buildLiteral = regexp.MustCompile(`NEVR-BUILD [^\x00]+\x00`)
)

// Build names the runtime build a run used: its NEVR-BUILD literal and the sha256 of the file.
type Build struct {
	Literal string `json:"literal"`
	SHA256  string `json:"sha256"`
	Path    string `json:"path"`
}

// ReadBuild reads the NEVR-BUILD literal of a runtime DLL (one occurrence, NUL-bounded) and the file's sha256. A file with none, or
// more than one, is an error: a result that names no build, or an ambiguous one, would not say what ran.
func ReadBuild(path string) (Build, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return Build{}, err
	}
	if n := bytes.Count(data, []byte(buildPrefix)); n != 1 {
		return Build{}, fmt.Errorf("%s holds %d occurrences of %q, want exactly one", path, n, buildPrefix)
	}
	m := buildLiteral.Find(data)
	if m == nil {
		return Build{}, fmt.Errorf("%s: the %q literal is not bounded by a NUL", path, buildPrefix)
	}
	if !utf8.Valid(m) {
		return Build{}, fmt.Errorf("%s: the %q literal is not UTF-8, so a result could not carry it as it is", path, buildPrefix)
	}
	sum := sha256.Sum256(data)
	return Build{Literal: string(bytes.TrimSuffix(m, []byte{0})), SHA256: hex.EncodeToString(sum[:]), Path: path}, nil
}

// PassRecord is one pass of a scenario: the values it read, each with the log file, line and text it came from, or why it could
// not be read. A pass that did not read is red.
type PassRecord struct {
	Index  int             `json:"index"`
	Checks []harness.Check `json:"checks,omitempty"`
	Error  string          `json:"error,omitempty"`
}

// Failed reports whether the pass is red: it could not be read, or a value differs from the one it must read.
func (p PassRecord) Failed() bool {
	if p.Error != "" {
		return true
	}
	for _, c := range p.Checks {
		if !c.OK {
			return true
		}
	}
	return false
}

// ReadPassRecord reads one pass's values from its window of the game's log (harness.ReadPass) and records them; a value that is
// missing or ambiguous is the pass's error, not a reason to stop the run.
func ReadPassRecord(index int, window *gamelog.Log, expects []harness.Expect) PassRecord {
	res, err := harness.ReadPass(window, expects)
	if err != nil {
		return PassRecord{Index: index, Error: err.Error()}
	}
	return PassRecord{Index: index, Checks: res.Checks}
}

// Meta is what the result says about the run beside the lifecycle.
type Meta struct {
	Scenario string
	Build    Build
	User     string
	Start    time.Time
	End      time.Time
	// Config is the configuration the run was given (the -config flag), nil when it was given none.
	Config *ConfigRecord
}

// Document is the result of one run: result.json (ADR 0052 decision 3).
type Document struct {
	Scenario string `json:"scenario"`
	Build    Build  `json:"build"`
	User     string `json:"user"`
	Start    string `json:"start"`
	End      string `json:"end"`
	Result
	Passes []PassRecord `json:"passes"`
	// Config is the configuration the run was given: its path and sha256, never its contents. Absent without the -config flag.
	Config *ConfigRecord `json:"config,omitempty"`
}

// NewDocument joins the lifecycle's result and the passes. The verdict is red when the lifecycle is, or when a pass is; the failed
// step then names the first red pass.
func NewDocument(meta Meta, res Result, passes []PassRecord) (Document, error) {
	if !scenarioName.MatchString(meta.Scenario) {
		return Document{}, fmt.Errorf("a scenario name is letters, digits, _ and -: %q", meta.Scenario)
	}
	doc := Document{
		Scenario: meta.Scenario, Build: meta.Build, User: meta.User, Result: res, Passes: passes, Config: meta.Config,
		Start: meta.Start.UTC().Format(timeLayout), End: meta.End.UTC().Format(timeLayout),
	}
	for _, p := range passes {
		if p.Failed() {
			doc.Verdict = VerdictRed
			if doc.FailedStep == "" {
				doc.FailedStep = fmt.Sprintf("pass %d", p.Index)
			}
		}
	}
	return doc, nil
}

// RunDirName is the name of a run's directory under <work root>/game-harness/runs: the UTC stamp and the scenario.
func RunDirName(start time.Time, scenario string) (string, error) {
	if !scenarioName.MatchString(scenario) {
		return "", fmt.Errorf("a scenario name is letters, digits, _ and -: %q", scenario)
	}
	return start.UTC().Format(stampLayout) + "-" + scenario, nil
}

// RunsDir is <work root>/game-harness/runs.
func RunsDir(workRoot string) string { return filepath.Join(workRoot, harnessDirName, runsDirName) }

// WriteResult writes the document as <work root>/game-harness/runs/<stamp>-<scenario>/result.json, made with O_EXCL: a result is
// never written over another. It returns the path.
func WriteResult(workRoot string, doc Document, start time.Time) (string, error) {
	name, err := RunDirName(start, doc.Scenario)
	if err != nil {
		return "", err
	}
	dir := filepath.Join(RunsDir(workRoot), name)
	if err := os.MkdirAll(RunsDir(workRoot), resultDirMode); err != nil {
		return "", err
	}
	if err := os.Mkdir(dir, resultDirMode); err != nil { // not MkdirAll: a directory or a link already there is another run's, never shared
		return "", fmt.Errorf("the run directory of this scenario and second: %w", err)
	}
	return WriteResultIn(dir, doc)
}

// WriteResultIn writes the document as result.json in dir, the run's directory that Execute made (with Mkdir, so it is the run's
// own), made with O_EXCL: a result is never written over another. It returns the path.
func WriteResultIn(dir string, doc Document) (string, error) {
	if !scenarioName.MatchString(doc.Scenario) {
		return "", fmt.Errorf("a scenario name is letters, digits, _ and -: %q", doc.Scenario)
	}
	data, err := json.MarshalIndent(doc, "", "  ")
	if err != nil {
		return "", err
	}
	path := filepath.Join(dir, resultName)
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, resultFileMode)
	if err != nil {
		return "", err
	}
	if _, err := f.Write(append(data, '\n')); err != nil {
		f.Close()
		return "", err
	}
	return path, f.Close()
}
