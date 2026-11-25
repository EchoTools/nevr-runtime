package main

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

// File and directory modes of the files a test writes.
const (
	filePerm = 0o644
)

const good = `docs: a change (Refs #1)

## Search statement
- ` + "`git grep -n x`" + `: one hit.

## Symbols
Edited: a.

## Commands and results
- ` + "`just build`" + `: exit 0.

## Mutants
None: prose.

## Platform parity
Docs.

Co-Authored-By: A <a@example.org>
`

func runOn(t *testing.T, msg string) (int, string) {
	t.Helper()
	p := filepath.Join(t.TempDir(), "msg")
	if err := os.WriteFile(p, []byte(msg), filePerm); err != nil {
		t.Fatal(err)
	}
	var o, e bytes.Buffer
	code := execute([]string{"-file", p}, &o, &e)
	return code, o.String() + e.String()
}

func TestGreenCompleteMessage(t *testing.T) {
	if code, out := runOn(t, good); code != 0 {
		t.Fatalf("code %d: %s", code, out)
	}
}

// Planted violation: each section removed in turn is named and refused.
func TestPlantedMissingSectionIsRefused(t *testing.T) {
	for _, h := range []string{"## Search statement", "## Symbols", "## Mutants", "## Platform parity", "## Commands and results"} {
		code, out := runOn(t, strings.Replace(good, h, "## Other", 1))
		if code != 1 || !strings.Contains(out, "missing:") {
			t.Errorf("%s removed: code %d: %s", h, code, out)
		}
	}
}

func TestPlantedNoExitIssueTrailer(t *testing.T) {
	feat := strings.Replace(good, "docs: a change", "feat: a change", 1)
	for _, c := range []struct{ msg, from, to string }{
		{good, "exit 0", "ran"}, {feat, "Refs #1", "later"}, {good, "Co-Authored-By:", "By:"},
	} {
		if code, out := runOn(t, strings.Replace(c.msg, c.from, c.to, 1)); code != 1 {
			t.Errorf("%q: code %d: %s", c.from, code, out)
		}
	}
}

func TestDocsNeedsNoIssue(t *testing.T) {
	if code, out := runOn(t, strings.Replace(good, " (Refs #1)", "", 1)); code != 0 {
		t.Fatalf("code %d: %s", code, out)
	}
}

func TestFixNeedsSiblings(t *testing.T) {
	fix := strings.Replace(good, "docs: a change", "fix(x): a change", 1)
	if code, out := runOn(t, fix); code != 1 || !strings.Contains(out, "Siblings") {
		t.Fatalf("code %d: %s", code, out)
	}
	if code, out := runOn(t, fix+"\n## Siblings\nnone.\n"); code != 0 {
		t.Fatalf("code %d: %s", code, out)
	}
}

func TestEmptySectionIsMissing(t *testing.T) {
	if code, _ := runOn(t, strings.Replace(good, "Edited: a.", "", 1)); code != 1 {
		t.Fatal("an empty section passed")
	}
}

func TestBadFlags(t *testing.T) {
	var o, e bytes.Buffer
	if code := execute(nil, &o, &e); code != exitUsage {
		t.Fatalf("code %d", code)
	}
}

// Green on the tree: a real commit on origin/main that carries the sections and exactly one agent trailer, and no trailer
// that names a model or the author. The pin is on origin/main, so the test runs in any clone of the repository. Landed
// history is not rewritten: commits that name a model or the author in a trailer are refused by the rule and not pinned.
func TestRealCommitOfTheTreePasses(t *testing.T) {
	const rev = "5e2c366d6"
	if _, err := exec.Command("git", "-C", "../../..", "rev-parse", rev).Output(); err != nil {
		t.Skip("commit " + rev + " is not in this clone")
	}
	var o, e bytes.Buffer
	if code := execute([]string{"-repo", "../../..", "-rev", rev}, &o, &e); code != 0 {
		t.Fatalf("code %d: %s%s", code, o.String(), e.String())
	}
}

// Planted violation of the logging rule: a run that leaves no record in the tools log fails here. The run is the real
// command through its own entry point, on a state directory of the test's own.
func TestARunIsRecordedInTheToolsLog(t *testing.T) {
	env := testkit.Env(t)
	p := filepath.Join(t.TempDir(), "msg")
	if err := os.WriteFile(p, []byte(good), filePerm); err != nil {
		t.Fatal(err)
	}
	args := []string{"-file", p}
	var o, e bytes.Buffer
	code := run(args, testkit.Getenv(env), &o, &e)
	if code != 0 {
		t.Fatalf("exit %d: %s%s", code, o.String(), e.String())
	}
	testkit.RequireRunRecorded(t, env, "commit-evidence", code, args)
}

const noIssueReason = "one-shot cleanup with no issue behind it"

// A model's trailer beside the agent's is refused in the tool's own output form: a "missing:" line that quotes the line.
func TestAModelTrailerIsRefusedAsAMissingLine(t *testing.T) {
	const modelLine = "Co-Authored-By: Claude Haiku 5.5 <agents@sprock.io>"
	msg := strings.Replace(good, "Co-Authored-By: A <a@example.org>", "Co-Authored-By: nevr-runtime-engineer <agents@sprock.io>\n"+modelLine, 1)
	code, out := runOn(t, msg)
	if code != 1 || !strings.Contains(out, "missing: a Co-Authored-By trailer names a model") || !strings.Contains(out, "\""+modelLine+"\"") {
		t.Fatalf("code %d: %s", code, out)
	}
}

// commitBy makes a commit with the given author address and message in a throwaway repository and returns its directory.
// The message is written with --cleanup=whitespace, so its "## " headings survive.
func commitBy(t *testing.T, author, msg string) string {
	t.Helper()
	dir := t.TempDir()
	mp := filepath.Join(dir, "msg")
	if err := os.WriteFile(mp, []byte(msg), filePerm); err != nil {
		t.Fatal(err)
	}
	env := append(os.Environ(), "GIT_AUTHOR_NAME=Test", "GIT_AUTHOR_EMAIL="+author,
		"GIT_COMMITTER_NAME=Test", "GIT_COMMITTER_EMAIL="+author)
	for _, args := range [][]string{
		{"init", "-q"},
		{"commit", "-q", "--allow-empty", "--no-gpg-sign", "--cleanup=whitespace", "-F", mp},
	} {
		cmd := exec.Command("git", append([]string{"-C", dir}, args...)...)
		cmd.Env = env
		if out, err := cmd.CombinedOutput(); err != nil {
			t.Fatalf("git %v: %v: %s", args, err, out)
		}
	}
	return dir
}

// The -rev mode reads the author from the commit: a trailer naming that author is refused there, and a commit whose only
// other trailers are an agent and a person's credit is accepted.
func TestRevModeReadsTheAuthorFromTheCommit(t *testing.T) {
	self := strings.Replace(good, "Co-Authored-By: A <a@example.org>", "Co-Authored-By: nevr-runtime-engineer <agents@sprock.io>\nCo-Authored-By: Andrew Bates <a@sprock.io>", 1)
	var o, e bytes.Buffer
	if code := execute([]string{"-repo", commitBy(t, "a@sprock.io", self), "-rev", "HEAD"}, &o, &e); code != 1 || !strings.Contains(o.String(), "the author is not a co-author") {
		t.Fatalf("own address: code %d: %s%s", code, o.String(), e.String())
	}
	credit := strings.Replace(good, "Co-Authored-By: A <a@example.org>", "Co-Authored-By: nevr-runtime-engineer <agents@sprock.io>\nCo-Authored-By: Jane <12345+jane@users.noreply.github.com>", 1)
	o.Reset()
	e.Reset()
	if code := execute([]string{"-repo", commitBy(t, "a@sprock.io", credit), "-rev", "HEAD"}, &o, &e); code != 0 {
		t.Fatalf("person credit: code %d: %s%s", code, o.String(), e.String())
	}
}

func TestNoIssueTrailerPassesAndNeedsAReason(t *testing.T) {
	for _, kind := range []string{"fix", "feat"} {
		msg := strings.Replace(good, "docs: a change (Refs #1)", kind+": a change", 1) + "\n## Siblings\nnone.\n"
		if code, out := runOn(t, msg); code != 1 || !strings.Contains(out, "No-Issue: <reason>") {
			t.Errorf("%s without trailer: code %d: %s", kind, code, out)
		}
		if code, out := runOn(t, msg+"\nno-issue: "+noIssueReason+"\n"); code != 0 {
			t.Errorf("%s with trailer: code %d: %s", kind, code, out)
		}
		for _, bad := range []string{"No-Issue:   ", " No-Issue: " + noIssueReason} {
			if code, out := runOn(t, msg+"\n"+bad+"\n"); code != 1 || !strings.Contains(out, "an issue reference") {
				t.Errorf("%s with %q: code %d: %s", kind, bad, code, out)
			}
		}
	}
}
