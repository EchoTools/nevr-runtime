package main

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// privateMode is the mode of the files the tests make.
const (
	privateMode    = 0o600
	privateDirMode = 0o750
)

const ledgerHeader = "| artifact | owner | purpose | remove-when |\n|---|---|---|---|\n"

// runGit runs git in dir and fails the test on a nonzero exit.
func runGit(t *testing.T, dir string, args ...string) string {
	t.Helper()
	cmd := exec.Command("git", append([]string{"-C", dir}, args...)...)
	cmd.Env = append(os.Environ(), "GIT_CONFIG_GLOBAL=/dev/null", "GIT_CONFIG_SYSTEM=/dev/null",
		"GIT_AUTHOR_NAME=t", "GIT_AUTHOR_EMAIL=t@example.com", "GIT_COMMITTER_NAME=t", "GIT_COMMITTER_EMAIL=t@example.com")
	out, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("git %v: %v\n%s", args, err, out)
	}
	return strings.TrimSpace(string(out))
}

// repoWithOrigin makes a checkout whose origin holds main, and returns the checkout.
func repoWithOrigin(t *testing.T) string {
	t.Helper()
	root := t.TempDir()
	origin := filepath.Join(root, "origin.git")
	main := filepath.Join(root, "main")
	runGit(t, root, "init", "-q", "--bare", "-b", "main", origin)
	runGit(t, root, "init", "-q", "-b", "main", main)
	if err := os.WriteFile(filepath.Join(main, "f"), []byte("x"), privateMode); err != nil {
		t.Fatal(err)
	}
	runGit(t, main, "add", "f")
	runGit(t, main, "-c", "commit.gpgsign=false", "commit", "-q", "-m", "init")
	runGit(t, main, "remote", "add", "origin", origin)
	runGit(t, main, "push", "-q", "origin", "main")
	return main
}

func call(t *testing.T, env map[string]string, args ...string) (int, string, string) {
	t.Helper()
	full := map[string]string{"XDG_STATE_HOME": t.TempDir()}
	for k, v := range env {
		full[k] = v
	}
	var out, errb bytes.Buffer
	code := run(args, func(k string) string { return full[k] }, &out, &errb)
	return code, out.String(), errb.String()
}

func TestCreatesTheWorktreeLockDescriptionAndLedgerRow(t *testing.T) {
	main := repoWithOrigin(t)
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	code, _, errs := call(t, map[string]string{"REAP_LEDGER": ledger}, "-repo", main, "-purpose", "a test unit", "seat-a/12-slug")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errs)
	}
	wt := filepath.Join(main, ".claude", "worktrees", "seat-a", "12-slug")
	if got := runGit(t, wt, "rev-parse", "HEAD"); got != runGit(t, main, "rev-parse", "origin/main") {
		t.Fatalf("worktree HEAD %s is not origin/main", got)
	}
	if got := runGit(t, wt, "branch", "--show-current"); got != "seat-a/12-slug" {
		t.Fatalf("branch %q", got)
	}
	if out, err := exec.Command("git", "-C", main, "config", "--get", "branch.seat-a/12-slug.remote").Output(); err == nil {
		t.Fatalf("branch tracks an upstream: %s", out)
	}
	if got := runGit(t, main, "config", "branch.seat-a/12-slug.description"); !strings.HasPrefix(got, "seat-a: delete when it lands") {
		t.Fatalf("description %q", got)
	}
	if list := runGit(t, main, "worktree", "list", "--porcelain"); !strings.Contains(list, "locked seat-a: delete when it lands") {
		t.Fatalf("worktree not locked with a reason:\n%s", list)
	}
	row, err := os.ReadFile(ledger)
	if err != nil {
		t.Fatal(err)
	}
	want := ledgerHeader + "| .claude/worktrees/seat-a/12-slug (branch seat-a/12-slug) | seat-a | a test unit | when it lands on origin/main or is abandoned |\n"
	if string(row) != want {
		t.Fatalf("ledger:\n%s\nwant:\n%s", row, want)
	}
}

func TestDefaultLedgerIsMadeInTheWorkRoot(t *testing.T) {
	main := repoWithOrigin(t)
	wr := filepath.Join(t.TempDir(), "wr")
	code, _, errs := call(t, map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr}, "-repo", main, "seat-b/x")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errs)
	}
	got, err := os.ReadFile(filepath.Join(wr, "LEDGER.md"))
	if err != nil {
		t.Fatal(err)
	}
	if !strings.HasPrefix(string(got), ledgerHeader+"| .claude/worktrees/seat-b/x (branch seat-b/x) | seat-b |") {
		t.Fatalf("default ledger:\n%s", got)
	}
}

func TestAnEmptyReapLedgerIsTheDefault(t *testing.T) {
	main := repoWithOrigin(t)
	wr := filepath.Join(t.TempDir(), "wr")
	env := map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr, "REAP_LEDGER": ""}
	if code, _, errs := call(t, env, "-repo", main, "seat-c/x"); code != 0 {
		t.Fatalf("exit %d: %s", code, errs)
	}
	got, err := os.ReadFile(filepath.Join(wr, "LEDGER.md"))
	if err != nil || !strings.HasPrefix(string(got), ledgerHeader+"| .claude/worktrees/seat-c/x ") {
		t.Fatalf("ledger %q, err %v", got, err)
	}
}

func TestABranchNameGitRejectsIsRefusedBeforeAnyLedgerIsMade(t *testing.T) {
	main := repoWithOrigin(t)
	wr := filepath.Join(t.TempDir(), "wr")
	for _, name := range []string{"seat-a/b..c", "seat-a/x.lock"} {
		if code, _, _ := call(t, map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr}, "-repo", main, name); code == 0 {
			t.Errorf("%s: exit 0", name)
		}
	}
	if _, err := os.Stat(wr); err == nil {
		t.Fatal("a refusal made the work root")
	}
}

func TestANamedLedgerThatCannotBeAppendedToIsRefusedBeforeTheWorktree(t *testing.T) {
	main := repoWithOrigin(t)
	dir := t.TempDir() // a directory cannot be appended to
	if code, _, _ := call(t, map[string]string{"REAP_LEDGER": dir}, "-repo", main, "seat-a/x"); code == 0 {
		t.Fatal("exit 0 for a ledger that is a directory")
	}
	if list := runGit(t, main, "worktree", "list", "--porcelain"); strings.Count(list, "worktree ") != 1 {
		t.Fatalf("a refused ledger left a worktree:\n%s", list)
	}
}

func TestADefaultLedgerThatCannotBeAppendedToIsRefusedBeforeTheWorktree(t *testing.T) {
	main := repoWithOrigin(t)
	wr := t.TempDir()
	if err := os.Mkdir(filepath.Join(wr, "LEDGER.md"), privateDirMode); err != nil { // a directory cannot be appended to
		t.Fatal(err)
	}
	if code, _, _ := call(t, map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr}, "-repo", main, "seat-a/x"); code == 0 {
		t.Fatal("exit 0 for a default ledger that is a directory")
	}
	if list := runGit(t, main, "worktree", "list", "--porcelain"); strings.Count(list, "worktree ") != 1 {
		t.Fatalf("a refused ledger left a worktree:\n%s", list)
	}
}

func TestRefusalsChangeNothing(t *testing.T) {
	main := repoWithOrigin(t)
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	env := map[string]string{"REAP_LEDGER": ledger}
	cases := map[string][]string{
		"no seat prefix":           {"-repo", main, "slug-only"},
		"three components":         {"-repo", main, "a/b/c"},
		"pipe in purpose":          {"-repo", main, "-purpose", "a | b", "seat-a/x"},
		"no argument":              {"-repo", main},
		"unsafe character":         {"-repo", main, "seat-a/x y"},
		"dot in the seat":          {"-repo", main, "seat.a/x"},
		"a named ledger is absent": {"-repo", main, "seat-a/y"},
	}
	for name, args := range cases {
		e := env
		if name == "a named ledger is absent" {
			e = map[string]string{"REAP_LEDGER": filepath.Join(t.TempDir(), "absent.md")}
		}
		if code, _, _ := call(t, e, args...); code == 0 {
			t.Errorf("%s: exit 0, want a refusal", name)
		}
	}
	if list := runGit(t, main, "worktree", "list", "--porcelain"); strings.Count(list, "worktree ") != 1 {
		t.Fatalf("a refusal made a worktree:\n%s", list)
	}
	if got, _ := os.ReadFile(ledger); string(got) != ledgerHeader {
		t.Fatalf("a refusal wrote the ledger:\n%s", got)
	}
}

func TestExistingBranchOrPathIsRefusedBeforeAnyLedgerIsMade(t *testing.T) {
	main := repoWithOrigin(t)
	runGit(t, main, "branch", "seat-a/taken")
	wr := filepath.Join(t.TempDir(), "wr")
	if code, _, _ := call(t, map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr}, "-repo", main, "seat-a/taken"); code == 0 {
		t.Fatal("exit 0 for an existing branch")
	}
	if err := os.MkdirAll(filepath.Join(main, ".claude", "worktrees", "seat-a", "dir"), privateDirMode); err != nil {
		t.Fatal(err)
	}
	if code, _, _ := call(t, map[string]string{"NEVR_RUNTIME_WORK_ROOT": wr}, "-repo", main, "seat-a/dir"); code == 0 {
		t.Fatal("exit 0 for an existing path")
	}
	if _, err := os.Stat(wr); err == nil {
		t.Fatal("a refusal made the work root")
	}
}

func TestExistingBranchIsRefusedBeforeTheLedgerIsWritten(t *testing.T) {
	main := repoWithOrigin(t)
	runGit(t, main, "branch", "seat-a/taken")
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	code, _, _ := call(t, map[string]string{"REAP_LEDGER": ledger}, "-repo", main, "seat-a/taken")
	if code == 0 {
		t.Fatal("exit 0 for an existing branch")
	}
	if got, _ := os.ReadFile(ledger); string(got) != ledgerHeader {
		t.Fatalf("ledger written for a refused worktree:\n%s", got)
	}
}

// localRepo makes a checkout with no remote: its main has two commits, and the branch release/x points at the first.
func localRepo(t *testing.T) (main, first string) {
	t.Helper()
	main = filepath.Join(t.TempDir(), "main")
	runGit(t, filepath.Dir(main), "init", "-q", "-b", "main", main)
	if err := os.WriteFile(filepath.Join(main, "f"), []byte("one"), privateMode); err != nil {
		t.Fatal(err)
	}
	runGit(t, main, "add", "f")
	runGit(t, main, "-c", "commit.gpgsign=false", "commit", "-q", "-m", "one")
	first = runGit(t, main, "rev-parse", "HEAD")
	runGit(t, main, "branch", "release/x")
	if err := os.WriteFile(filepath.Join(main, "f"), []byte("two"), privateMode); err != nil {
		t.Fatal(err)
	}
	runGit(t, main, "-c", "commit.gpgsign=false", "commit", "-q", "-am", "two")
	return main, first
}

// A local release-line base needs no fetch (there is no origin here), cuts the branch from that base rather than from main,
// and names it in the lock reason and in the ledger row.
func TestABaseThatIsALocalBranchIsCutFromItAndNamedNoFetch(t *testing.T) {
	main, first := localRepo(t)
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	code, _, errs := call(t, map[string]string{"REAP_LEDGER": ledger}, "-repo", main, "-base", "release/x", "seat-b/7-slug")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errs)
	}
	wt := filepath.Join(main, ".claude", "worktrees", "seat-b", "7-slug")
	if got := runGit(t, wt, "rev-parse", "HEAD"); got != first {
		t.Fatalf("worktree HEAD %s is not release/x (%s), it is not cut from the base", got, first)
	}
	if got := runGit(t, main, "config", "branch.seat-b/7-slug.description"); got != "seat-b: delete when it lands on release/x or is abandoned" {
		t.Fatalf("description %q does not name the base", got)
	}
	if list := runGit(t, main, "worktree", "list", "--porcelain"); !strings.Contains(list, "locked seat-b: delete when it lands on release/x or is abandoned") {
		t.Fatalf("lock reason does not name the base:\n%s", list)
	}
	row, err := os.ReadFile(ledger)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(row), "| when it lands on release/x or is abandoned |") {
		t.Fatalf("ledger row does not name the base:\n%s", row)
	}
}

// An origin/<branch> base that exists only on the remote is fetched, then cut from: the commit check needs the fetched ref.
func TestAnOriginBaseOnlyOnTheRemoteIsFetchedAndCutFrom(t *testing.T) {
	main := repoWithOrigin(t)
	origin := runGit(t, main, "remote", "get-url", "origin")
	other := filepath.Join(t.TempDir(), "other")
	runGit(t, filepath.Dir(other), "clone", "-q", origin, other)
	runGit(t, other, "checkout", "-q", "-b", "rel")
	if err := os.WriteFile(filepath.Join(other, "g"), []byte("y"), privateMode); err != nil {
		t.Fatal(err)
	}
	runGit(t, other, "add", "g")
	runGit(t, other, "-c", "commit.gpgsign=false", "commit", "-q", "-m", "rel")
	runGit(t, other, "push", "-q", "origin", "rel")
	want := runGit(t, other, "rev-parse", "HEAD")
	if out, _ := exec.Command("git", "-C", main, "rev-parse", "--verify", "--quiet", "refs/remotes/origin/rel").CombinedOutput(); len(out) != 0 {
		t.Fatal("origin/rel is already fetched: the test must start from a base that exists only on the remote")
	}
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	code, _, errs := call(t, map[string]string{"REAP_LEDGER": ledger}, "-repo", main, "-base", "origin/rel", "seat-c/9-slug")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, errs)
	}
	wt := filepath.Join(main, ".claude", "worktrees", "seat-c", "9-slug")
	if got := runGit(t, wt, "rev-parse", "HEAD"); got != want {
		t.Fatalf("worktree HEAD %s is not origin/rel (%s)", got, want)
	}
}

// A base that is not a commit of the repository is refused before the worktree, the branch or the ledger row is made.
func TestABaseThatIsNotACommitIsRefusedBeforeAnyWrite(t *testing.T) {
	main, _ := localRepo(t)
	ledger := filepath.Join(t.TempDir(), "LEDGER.md")
	if err := os.WriteFile(ledger, []byte(ledgerHeader), privateMode); err != nil {
		t.Fatal(err)
	}
	code, _, errs := call(t, map[string]string{"REAP_LEDGER": ledger}, "-repo", main, "-base", "no/such-base", "seat-b/8-slug")
	if code != 1 || !strings.Contains(errs, "is not a commit of this repository") {
		t.Fatalf("exit %d, stderr %q: want a refusal naming the base", code, errs)
	}
	if _, err := os.Lstat(filepath.Join(main, ".claude", "worktrees", "seat-b", "8-slug")); err == nil {
		t.Fatal("a worktree was made for a refused base")
	}
	if row, _ := os.ReadFile(ledger); string(row) != ledgerHeader {
		t.Fatalf("the ledger was written for a refused base:\n%s", row)
	}
	if out, _ := exec.Command("git", "-C", main, "show-ref", "--verify", "--quiet", "refs/heads/seat-b/8-slug").CombinedOutput(); len(out) != 0 {
		t.Fatalf("a branch was made: %s", out)
	}
}

// The help flag is not an unknown flag: it prints the usage and the defined flags, with no note about another build.
func TestTheHelpFlagDoesNotBlameAnotherBuild(t *testing.T) {
	code, _, errs := call(t, map[string]string{}, "-h")
	if code != exitUsage || strings.Contains(errs, "this build defines") {
		t.Fatalf("exit %d, stderr %q: want the usage with no note about another build", code, errs)
	}
}

// A flag this build does not define is named, and the flags it does define are listed, so the caller can see that the
// build comes from another checkout (#2929) instead of reading only a bare flag error.
func TestAnUnknownFlagNamesTheFlagsThisBuildDefines(t *testing.T) {
	code, _, errs := call(t, map[string]string{}, "-no-such-flag", "seat-c/9-slug")
	if code != exitUsage || !strings.Contains(errs, "this build defines -base, -purpose, -repo") {
		t.Fatalf("exit %d, stderr %q: want the defined flags named", code, errs)
	}
}

// Every flag a document names on a `just new-worktree` line is a flag this build defines, so no document promises a flag
// that the build the recipe runs does not have (#2929). The documents are read from the checkout the test runs in.
func TestEveryFlagADocumentedUsageNamesIsDefinedByThisBuild(t *testing.T) {
	fl, _, _, _ := newFlagSet(new(bytes.Buffer))
	defined := map[string]bool{}
	for _, name := range strings.Split(definedFlags(fl), ", ") {
		defined[name] = true
	}
	root := filepath.Join("..", "..", "..")
	named := 0
	for _, doc := range []string{"AGENTS.md", "docs/standards/branches.md", "RELEASING.md", "justfile"} {
		data, err := os.ReadFile(filepath.Join(root, doc))
		if err != nil {
			t.Fatal(err)
		}
		for _, line := range strings.Split(string(data), "\n") {
			i := strings.Index(line, "just new-worktree")
			if i < 0 {
				continue
			}
			for _, tok := range strings.Fields(line[i:]) {
				tok = strings.Trim(tok, "[]`();,.:")
				if len(tok) < 2 || !strings.HasPrefix(tok, "-") || strings.HasPrefix(tok, "--") {
					continue
				}
				named++
				if !defined[tok] {
					t.Errorf("%s names %s on a new-worktree line, and this build does not define it: %q", doc, tok, line)
				}
			}
		}
	}
	if named == 0 {
		t.Fatal("no document names a flag on a new-worktree line: the check would pass on nothing")
	}
}
