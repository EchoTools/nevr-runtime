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

// gitRefusesDubiousOwner is the exit code git gives when a repository's owner is another account and no safe.directory
// setting covers it.
const gitRefusesDubiousOwner = 128

// checkoutDirMode is the permission bits of the throwaway checkout's directory in the default-work-root test.
const checkoutDirMode = 0o755

// childEnv runs the rig once and returns the environment go test was started with, for the keys the fake records.
func (r *rig) childEnv(t *testing.T) map[string]string {
	t.Helper()
	r.run()
	calls := r.fake.Calls(t)
	if len(calls) != 1 {
		t.Fatalf("go was called %d times, want 1", len(calls))
	}
	return calls[0].Env
}

// #2813: a test in the go-test child calls testkit.Env, and testkit.Env scopes safe.directory to the work root the child
// sees. The child's own NEVR_RUNTIME_WORK_ROOT is its scratch folder, so the scope has to come from the caller's real work
// root, which the runner passes beside it for the scope only. These tests read the child's environment as the child's
// tests do, and run git on a repository under the real work root that another account owns (GIT_TEST_ASSUME_DIFFERENT_OWNER
// stands in for the other account) and on one outside it.
func TestGoTestReadsARepositoryAnotherAccountOwnsUnderTheCallersWorkRootOnly(t *testing.T) {
	t.Parallel()
	r := newRig(t, passingStream(), 0)
	realRoot := testkit.Getenv(r.env)("NEVR_RUNTIME_WORK_ROOT")
	realResolved, err := filepath.EvalSymlinks(realRoot)
	if err != nil {
		t.Fatal(err)
	}
	inside, outside := filepath.Join(realResolved, "inside"), filepath.Join(t.TempDir(), "outside")
	for _, repo := range []string{inside, outside} {
		cmd := exec.CommandContext(t.Context(), "git", "init", "-q", repo)
		cmd.Env = testkit.Env(t)
		if out, err := cmd.CombinedOutput(); err != nil {
			t.Fatalf("git init %s: %v\n%s", repo, err, out)
		}
	}
	calls := r.childEnv(t)
	// The scope the runner forwards is the caller's work root itself, not a parent or a child of it: a wider scope would
	// reach the outside repository, and a narrower one would not reach the inside one.
	if got := calls[testkit.SafeDirectoryRootEnv]; got != realRoot {
		t.Errorf("go test's %s = %q, want the caller's work root %q", testkit.SafeDirectoryRootEnv, got, realRoot)
	}
	env, err := testkit.EnvAt(t.TempDir(), func(k string) string { return calls[k] }, "", "GIT_TEST_ASSUME_DIFFERENT_OWNER=1")
	if err != nil {
		t.Fatal(err)
	}
	status := func(repo string) (int, string) {
		cmd := exec.CommandContext(t.Context(), "git", "-C", repo, "status", "--porcelain")
		cmd.Env = env
		out, _ := cmd.CombinedOutput()
		return cmd.ProcessState.ExitCode(), string(out)
	}
	if code, out := status(inside); code != 0 {
		t.Errorf("git status under the caller's real work root: exit %d, want 0 (the scope covers it)\n%s", code, out)
	}
	if code, out := status(outside); code != gitRefusesDubiousOwner {
		t.Errorf("git status outside the real work root: exit %d, want %d (refused)\n%s", code, gitRefusesDubiousOwner, out)
	}
}

// The child keeps its own scratch folder as its work root: the caller's real work root reaches the child only as the
// safe.directory scope, so the tests' files stay out of it.
func TestGoTestKeepsItsScratchWorkRootApartFromTheCallersRealOne(t *testing.T) {
	t.Parallel()
	r := newRig(t, passingStream(), 0)
	realRoot := testkit.Getenv(r.env)("NEVR_RUNTIME_WORK_ROOT")
	calls := r.childEnv(t)
	if got := calls["NEVR_RUNTIME_WORK_ROOT"]; got == "" || got == realRoot {
		t.Errorf("go test's NEVR_RUNTIME_WORK_ROOT = %q, want its own scratch folder, not the caller's %q", got, realRoot)
	}
}

// #2813: with no NEVR_RUNTIME_WORK_ROOT the runner names the default work root, the per-user cache root
// ($XDG_CACHE_HOME/nevr-runtime-work), and that root is the scope go test gets. Not parallel: it changes the working
// directory to a throwaway checkout, as TestWithNoLogDirOrWorkRootTheDefaultIsTheCacheRoot does.
func TestWithNoWorkRootGoTestsScopeIsTheDefaultWorkRootInTheCache(t *testing.T) {
	f := testkit.Fake(t, "go", testkit.SafeDirectoryRootEnv)
	base, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	repo := filepath.Join(base, "nevr-runtime")
	if err := os.Mkdir(repo, checkoutDirMode); err != nil {
		t.Fatal(err)
	}
	testkit.Git(t, testkit.Env(t), repo, "init", "-q")
	t.Chdir(repo)
	env := testkit.WithPath(testkit.Env(t, "NEVR_RUNTIME_WORK_ROOT=", shelfEnv+"="+emptyShelf(t)), f.Dir())
	var out, errb bytes.Buffer
	if code := run(t.Context(), nil, testkit.Getenv(env), strings.NewReader(""), &out, &errb); code != 0 {
		t.Fatalf("exit %d: %s", code, errb.String())
	}
	calls := f.Calls(t)
	if len(calls) != 1 {
		t.Fatalf("go was called %d times, want 1", len(calls))
	}
	want := filepath.Join(testkit.Getenv(env)("XDG_CACHE_HOME"), "nevr-runtime-work")
	if got := calls[0].Env[testkit.SafeDirectoryRootEnv]; got != want {
		t.Errorf("go test's %s = %q, want the default work root in the per-user cache, %q", testkit.SafeDirectoryRootEnv, got, want)
	}
}
