package main

import (
	"reflect"
	"strings"
	"testing"
)

const (
	failSkill = "doc-paths: FAIL .claude/skills/nevr-cat-removal/SKILL.md names `station_icon_keys.h` — no file with that basename exists."
	failVeil  = "doc-paths: FAIL docs/quest/combat/ec.md claims `src/runtime/combat/veilnet.cpp` — no such path"
	failNew   = "doc-paths: FAIL docs/quest/combat/ec.md claims `src/runtime/combat/new_thing.cpp` — no such path"
	summary   = "doc-paths: 9 claimed path(s) do not exist. A document that names a path that is not there sends the next reader somewhere real and wrong."
)

func waiverOf(t *testing.T, lines ...string) []WaiverLine {
	t.Helper()
	var b strings.Builder
	for _, l := range lines {
		b.WriteString(l + "\towner-x\tend when the citation is fixed\n")
	}
	w, err := ParseWaiver(b.String())
	if err != nil {
		t.Fatalf("ParseWaiver: %v", err)
	}
	return w
}

// Red first: a new FAIL line that the waiver does not name stops the fold.
func TestNewFailLineStopsTheFold(t *testing.T) {
	report := failSkill + "\n" + failNew + "\n" + summary + "\n"
	res := Check(report, 1, waiverOf(t, failSkill, failVeil))
	if res.OK() {
		t.Fatalf("a FAIL line the waiver does not name must be red; got OK with waived=%v", res.Waived)
	}
	if !reflect.DeepEqual(res.Unwaived, []string{failNew}) {
		t.Fatalf("unwaived = %v, want the new line named", res.Unwaived)
	}
}

// A pre-existing FAIL line passes only when it is listed.
func TestPreExistingFailPassesOnlyWhenListed(t *testing.T) {
	report := failSkill + "\n" + failVeil + "\n" + summary + "\n"
	if res := Check(report, 1, waiverOf(t, failSkill)); res.OK() {
		t.Fatalf("an unlisted pre-existing FAIL must be red")
	}
	res := Check(report, 1, waiverOf(t, failSkill, failVeil))
	if !res.OK() {
		t.Fatalf("both lines listed: want OK, got unwaived=%v", res.Unwaived)
	}
	if !reflect.DeepEqual(res.Waived, []string{failSkill, failVeil}) {
		t.Fatalf("waived = %v, want both lines printed", res.Waived)
	}
}

// A waiver line that no longer fails is stale: reported, never a block (the fold that fixes the citation must not be blocked by its own waiver).
func TestStaleWaiverIsReportedNotBlocking(t *testing.T) {
	report := failSkill + "\n" + summary + "\n"
	res := Check(report, 1, waiverOf(t, failSkill, failVeil))
	if !res.OK() {
		t.Fatalf("a stale waiver must not block; got unwaived=%v", res.Unwaived)
	}
	if !reflect.DeepEqual(res.Stale, []string{key(failVeil)}) {
		t.Fatalf("stale = %v, want the unused waiver named", res.Stale)
	}
}

// A verifier that fails with no FAIL line cannot be waived: it is red.
func TestNonZeroWithoutFailLinesIsRed(t *testing.T) {
	report := "verify_doc_paths: gen/ and extern/ are filled by 'just worktree-setup'\n"
	if res := Check(report, 1, nil); res.OK() {
		t.Fatalf("a nonzero verifier exit with no FAIL line must be red")
	}
}

// Exit 0 from the verifier passes regardless of the waiver.
func TestCleanVerifierPasses(t *testing.T) {
	if res := Check("doc-paths: OK (all claimed repo paths resolve)\n", 0, nil); !res.OK() {
		t.Fatalf("a clean verifier must pass")
	}
}

// The waiver file names an owner and an end for every line; a line without them is refused.
func TestWaiverNeedsOwnerAndEnd(t *testing.T) {
	if _, err := ParseWaiver(failSkill + "\towner-x\n"); err == nil {
		t.Fatalf("a waiver line without an end condition must be refused")
	}
	if _, err := ParseWaiver(failSkill + "\t\tend\n"); err == nil {
		t.Fatalf("a waiver line with an empty owner must be refused")
	}
	w, err := ParseWaiver("# a comment\n\n" + failSkill + "\towner-x\tend\n")
	if err != nil || len(w) != 1 {
		t.Fatalf("comments and blank lines are skipped: got %d lines, err %v", len(w), err)
	}
}

// Matching is by key, the text before " — ": a verifier message whose explanation changes, with the same key, stays waived.
func TestMessageSuffixChangeStaysWaivedByKey(t *testing.T) {
	const key = "doc-paths: FAIL docs/quest/combat/ec.md claims `src/runtime/combat/veilnet.cpp`"
	waiver := waiverOf(t, key)
	report := key + " — no such path (reworded)\n" + summary + "\n"
	res := Check(report, 1, waiver)
	if !res.OK() {
		t.Fatalf("same key, new explanation must stay waived; unwaived=%v", res.Unwaived)
	}
}

// The measured records: be8cc8ff0 (9 lines, a subset) passes with the waiver; 0fcc292e6 (14 lines) passes; a new key stops.
func TestMeasuredRecordsPassWithTheWaiver(t *testing.T) {
	waiver := waiverOf(t, failSkill, failVeil)
	res := Check(failSkill+"\n"+failVeil+"\n"+summary+"\n", 1, waiver)
	if !res.OK() {
		t.Fatalf("a subset of the waiver must pass: unwaived=%v", res.Unwaived)
	}
}

// Red first: the verify recipe runs the verifier through this same gate. With only waived lines it passes; with one new line it is red.
func TestRunGatesTheVerifierOutput(t *testing.T) {
	waiver := waiverOf(t, failSkill, failVeil)
	onlyWaived := func() (string, int) { return failSkill + "\n" + failVeil + "\n" + summary + "\n", 1 }
	if res := RunGate(onlyWaived, waiver); !res.OK() {
		t.Fatalf("verify with only waived lines must pass; unwaived=%v", res.Unwaived)
	}
	withNew := func() (string, int) { return failSkill + "\n" + failNew + "\n" + summary + "\n", 1 }
	if res := RunGate(withNew, waiver); res.OK() {
		t.Fatalf("verify with a new FAIL line must be red")
	}
}

// Red first (nr-merge review, F1): a verifier that crashes after printing waived FAIL lines must not pass. The output stops at
// the traceback, so the docs after the crash were never checked.
func TestCrashAfterWaivedLinesIsRed(t *testing.T) {
	waiver := waiverOf(t, failSkill, failVeil)
	report := failSkill + "\n" + failVeil + "\nTraceback (most recent call last):\n  File \"tools/verify_doc_paths.py\", line 300\nKeyError: 'x'\n"
	if res := Check(report, 1, waiver); res.OK() {
		t.Fatalf("a verifier that crashed after waived lines must be red; the docs after the crash were not checked")
	}
}

// The verifier's closing summary is required when it exits nonzero: a run with waived FAIL lines and no closing summary is red.
func TestMissingClosingSummaryIsRed(t *testing.T) {
	waiver := waiverOf(t, failSkill)
	report := failSkill + "\n"
	if res := Check(report, 1, waiver); res.OK() {
		t.Fatalf("a nonzero exit without the verifier's closing summary must be red")
	}
}

// A traceback after the closing summary is red on its own (the summary alone would pass): only the traceback rule catches it.
func TestTracebackAfterSummaryIsRed(t *testing.T) {
	waiver := waiverOf(t, failSkill)
	report := failSkill + "\n" + summary + "\nTraceback (most recent call last):\nKeyError: 'x'\n"
	if res := Check(report, 1, waiver); res.OK() {
		t.Fatalf("a traceback after the summary must still be red")
	}
}
