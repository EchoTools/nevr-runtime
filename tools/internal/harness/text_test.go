package harness_test

import (
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/gamelog"
	"github.com/EchoTools/nevr-runtime/tools/internal/harness"
)

// The record of one selection: the tac mod's name is the value, a text, not a number (B1 harness, #2875).
const lineSelected = `{"schema":1,"ts":"2030-01-02T03:04:06.250Z","run":"r1","level":"info","tag":"NEVR.COMBAT","event":"selected","msg":"module=veilnet selected: UMBRAL VEIL (smoke)"}`

const (
	selectedName = "UMBRAL VEIL (smoke)"
	otherName    = "POINT (point)"
)

func ptrText(s string) *string { return &s }

var selectedQuery = gamelog.Query{Tag: "NEVR.COMBAT", Event: "selected", Msg: `selected: (?P<name>.+)$`}

func TestAMatchingTextValueIsAPassedCheckReadAsText(t *testing.T) {
	window := openFixture(t, lineSelected)
	res, err := harness.ReadPass(window, []harness.Expect{{Name: "selected", Query: selectedQuery, Capture: "name", WantText: ptrText(selectedName)}})
	if err != nil {
		t.Fatalf("ReadPass: %v", err)
	}
	if len(res.Checks) != 1 {
		t.Fatalf("checks = %d, want 1", len(res.Checks))
	}
	c := res.Checks[0]
	if !c.OK {
		t.Fatalf("a matching text is a failed check: %+v", c)
	}
	if c.Text != selectedName {
		t.Fatalf("the text read = %q, want %q", c.Text, selectedName)
	}
	if c.Value.File == "" || c.Value.Line == 0 {
		t.Fatalf("a text check keeps the record it read (file and line): %+v", c.Value)
	}
	if res.Failed() {
		t.Fatal("a pass with one matching text reports a failure")
	}
}

func TestAMismatchedTextValueIsAFailedCheckThatNamesWhatWasRead(t *testing.T) {
	window := openFixture(t, lineSelected)
	res, err := harness.ReadPass(window, []harness.Expect{{Name: "selected", Query: selectedQuery, Capture: "name", WantText: ptrText(otherName)}})
	if err != nil {
		t.Fatalf("ReadPass: %v", err)
	}
	c := res.Checks[0]
	if c.OK || !res.Failed() {
		t.Fatalf("a different text must be a failed check: %+v", c)
	}
	if c.Text != selectedName {
		t.Fatalf("the failed check reads %q, want %q", c.Text, selectedName)
	}
}

func TestTheTextComparisonIsExact(t *testing.T) {
	window := openFixture(t, lineSelected)
	res, err := harness.ReadPass(window, []harness.Expect{{Name: "selected", Query: selectedQuery, Capture: "name", WantText: ptrText("umbral veil (smoke)")}})
	if err != nil {
		t.Fatalf("ReadPass: %v", err)
	}
	if res.Checks[0].OK {
		t.Fatal("a text that differs only in case must be a failed check")
	}
}

func TestACaptureThatIsNotInThePatternIsAnError(t *testing.T) {
	window := openFixture(t, lineSelected)
	if _, err := harness.ReadPass(window, []harness.Expect{{Name: "selected", Query: selectedQuery, Capture: "missing", WantText: ptrText(selectedName)}}); err == nil {
		t.Fatal("a text capture the pattern does not name must be an error, not a guess")
	}
}

func TestWantAndWantTextTogetherAreAnError(t *testing.T) {
	window := openFixture(t, lineSelected)
	both := harness.Expect{Name: "selected", Query: selectedQuery, Capture: "name", Want: ptr(1), WantText: ptrText(selectedName)}
	if _, err := harness.ReadPass(window, []harness.Expect{both}); err == nil {
		t.Fatal("an expected value with a number and a text Want must be an error")
	}
}
