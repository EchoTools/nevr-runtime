package harness_test

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
)

// The records of one pass, one per line. The key set is the main log's (ADR 0027); the tags, events and values are invented
// fixtures for these tests, not behaviour the game has been shown to write.
const (
	lineStart = `{"schema":1,"ts":"2030-01-02T03:04:05.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"pass_start","msg":"pass 1 starts"}`
	lineHand  = `{"schema":1,"ts":"2030-01-02T03:04:06.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"hand_raised","msg":"hand raised height=1.25"}`
	lineEnd   = `{"schema":1,"ts":"2030-01-02T03:04:07.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"pass_end","msg":"pass 1 ends"}`
	lineText  = `{"schema":1,"ts":"2030-01-02T03:04:06.500Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"hand_raised","msg":"hand raised height=1.2.3"}`
	// lineLater is a second hand record outside the pass, after its end marker.
	lineLater = `{"schema":1,"ts":"2030-01-02T03:04:08.000Z","run":"r1","level":"info","tag":"NEVR.SCENARIO","event":"hand_raised","msg":"hand raised height=9.5"}`
)

// The fixture's line numbers, in file order: pass_start is line 1, hand_raised line 2, pass_end line 3.
const lineOfHand = 2

// The height the fixture's hand record holds, and a height it does not.
const (
	fixtureMode = 0o600
	handHeight  = 1.25
	otherHeight = 2.0
)

var handQuery = gamelog.Query{Tag: "NEVR.SCENARIO", Event: "hand_raised", Msg: `height=(?P<height>[-+0-9.eE]+)`}

func ptr(v float64) *float64 { return &v }

// openFixture writes lines to a main log named the way the runtime names one and opens it with gamelog.
func openFixture(t *testing.T, lines ...string) *gamelog.Log {
	t.Helper()
	path := filepath.Join(t.TempDir(), "nevr-20300102T030405Z.jsonl")
	if err := os.WriteFile(path, []byte(strings.Join(lines, "\n")+"\n"), fixtureMode); err != nil {
		t.Fatal(err)
	}
	log, err := gamelog.OpenMain(path)
	if err != nil {
		t.Fatal(err)
	}
	return log
}

// passWindow is the records strictly between the pass's start and end markers.
func passWindow(t *testing.T, log *gamelog.Log) *gamelog.Log {
	t.Helper()
	starts, err := log.Find(gamelog.Query{Tag: "NEVR.SCENARIO", Event: "pass_start"})
	if err != nil || len(starts) != 1 {
		t.Fatalf("want one pass_start, got %d (err %v)", len(starts), err)
	}
	ends, err := log.Find(gamelog.Query{Tag: "NEVR.SCENARIO", Event: "pass_end"})
	if err != nil || len(ends) != 1 {
		t.Fatalf("want one pass_end, got %d (err %v)", len(ends), err)
	}
	w, err := log.Window(starts[0], ends[0])
	if err != nil {
		t.Fatal(err)
	}
	return w
}

func TestReadPassReadsTheValueWithTheLineItCameFrom(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineEnd)
	res, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height", Want: ptr(handHeight)},
	})
	if err != nil {
		t.Fatal(err)
	}
	if len(res.Checks) != 1 {
		t.Fatalf("want one check, got %d", len(res.Checks))
	}
	c := res.Checks[0]
	if !c.OK || res.Failed() {
		t.Fatalf("want the value 1.25 to match, got %+v", c)
	}
	if c.Value.Number == nil || *c.Value.Number != handHeight {
		t.Fatalf("want number 1.25, got %v", c.Value.Number)
	}
	if c.Value.Line != lineOfHand || filepath.Base(c.Value.File) != "nevr-20300102T030405Z.jsonl" {
		t.Fatalf("want the value at line %d of the fixture, got %s:%d", lineOfHand, c.Value.File, c.Value.Line)
	}
}

func TestAWrongExpectedValueIsAFailedCheckNotAnError(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineEnd)
	res, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height", Want: ptr(otherHeight)},
	})
	if err != nil {
		t.Fatalf("a wrong Want is a result, not an error: %v", err)
	}
	if !res.Failed() || res.Checks[0].OK {
		t.Fatalf("want the check red for 2.0 against 1.25, got %+v", res.Checks[0])
	}
}

func TestANilWantReadsWithoutChecking(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineEnd)
	res, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height"},
	})
	if err != nil {
		t.Fatal(err)
	}
	if res.Failed() || !res.Checks[0].OK || res.Checks[0].Value.Number == nil {
		t.Fatalf("want the value read and unchecked, got %+v", res.Checks[0])
	}
}

func TestAMissingRecordInThePassIsAnError(t *testing.T) {
	log := openFixture(t, lineStart, lineEnd)
	_, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height"},
	})
	if err == nil || !strings.Contains(err.Error(), "no record in the pass") {
		t.Fatalf("want an error for a missing record, got %v", err)
	}
}

func TestAValueInTwoRecordsOfThePassIsAnError(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineHand, lineEnd)
	_, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height"},
	})
	if err == nil || !strings.Contains(err.Error(), "2 records in the pass match") {
		t.Fatalf("want an error naming two records, got %v", err)
	}
}

func TestAWindowLeavesOutTheRecordsAfterItsEnd(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineEnd, lineLater)
	res, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height", Want: ptr(handHeight)},
	})
	if err != nil {
		t.Fatalf("the record after the pass must not be in the window: %v", err)
	}
	if !res.Checks[0].OK {
		t.Fatalf("want 1.25 from inside the pass, got %+v", res.Checks[0])
	}
}

func TestACaptureThatIsNotANumberIsAnError(t *testing.T) {
	log := openFixture(t, lineStart, lineText, lineEnd)
	_, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height"},
	})
	if err == nil || !strings.Contains(err.Error(), "not a decimal number") {
		t.Fatalf("want an error for a non-number capture, got %v", err)
	}
}

func TestTheResultJSONCarriesFileLineAndOutcome(t *testing.T) {
	log := openFixture(t, lineStart, lineHand, lineEnd)
	res, err := harness.ReadPass(passWindow(t, log), []harness.Expect{
		{Name: "hand_height", Query: handQuery, Capture: "height", Want: ptr(otherHeight)},
	})
	if err != nil {
		t.Fatal(err)
	}
	raw, err := json.Marshal(res)
	if err != nil {
		t.Fatal(err)
	}
	var back struct {
		Checks []struct {
			OK    bool `json:"ok"`
			Value struct {
				File string `json:"file"`
				Line int    `json:"line"`
			} `json:"value"`
		} `json:"checks"`
	}
	if err := json.Unmarshal(raw, &back); err != nil {
		t.Fatal(err)
	}
	if len(back.Checks) != 1 || back.Checks[0].OK || back.Checks[0].Value.Line != lineOfHand ||
		!strings.HasSuffix(back.Checks[0].Value.File, "nevr-20300102T030405Z.jsonl") {
		t.Fatalf("want ok=false with file and line in the JSON, got %s", raw)
	}
}
