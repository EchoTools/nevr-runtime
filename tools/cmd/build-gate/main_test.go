package main

import (
	"bytes"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/buildgate"
)

func env(m map[string]string) func(string) string { return func(k string) string { return m[k] } }

func TestRunPassesTheCommandAndTheWorkRoot(t *testing.T) {
	var got buildgate.Options
	var argv []string
	code := run([]string{"-work-root", "/wr", "--", "cmake", "--build", "x"}, env(nil), &bytes.Buffer{},
		func(o buildgate.Options, a []string) int { got, argv = o, a; return 5 })
	if code != 5 || got.WorkRoot != "/wr" || strings.Join(argv, " ") != "cmake --build x" {
		t.Fatalf("code %d options %+v argv %v", code, got, argv)
	}
	// without the double dash too: the first word that is not a flag starts the command
	run([]string{"just", "build"}, env(map[string]string{"NEVR_RUNTIME_WORK_ROOT": "/envroot"}), &bytes.Buffer{},
		func(o buildgate.Options, a []string) int { got, argv = o, a; return 0 })
	if got.WorkRoot != "/envroot" || strings.Join(argv, " ") != "just build" {
		t.Fatalf("options %+v argv %v", got, argv)
	}
}

func TestRunWithNoWorkRootExitsWithItsOwnCode(t *testing.T) {
	var stderr bytes.Buffer
	// the old variable name alone is refused by runroot.WorkRoot, with the rename named
	code := run([]string{"x"}, env(map[string]string{"NEVR_WORK_ROOT": "/old"}), &stderr, nil)
	if code != buildgate.ExitNoWorkRoot || !strings.Contains(stderr.String(), "NEVR_RUNTIME_WORK_ROOT") {
		t.Fatalf("code %d %q", code, stderr.String())
	}
}

func TestRunWithoutACommandIsUsage(t *testing.T) {
	var stderr bytes.Buffer
	if code := run(nil, env(nil), &stderr, nil); code != buildgate.ExitUsage || !strings.Contains(stderr.String(), "usage:") {
		t.Fatalf("code %d %q", code, stderr.String())
	}
	if code := run([]string{"-nosuchflag"}, env(nil), &bytes.Buffer{}, nil); code != buildgate.ExitUsage {
		t.Fatalf("bad flag: code %d", code)
	}
}

func rootOf(t *testing.T, args []string, getenv func(string) string) (string, int, string) {
	t.Helper()
	var got buildgate.Options
	var stderr bytes.Buffer
	code := run(args, getenv, &stderr, func(o buildgate.Options, a []string) int { got = o; return 0 })
	return got.WorkRoot, code, stderr.String()
}

// With no flag and no override the work root is the per-user cache root, from whatever directory the gate is started in.
func TestWorkRootIsThePerUserCacheRoot(t *testing.T) {
	t.Chdir(t.TempDir())
	got, code, stderr := rootOf(t, []string{"x"}, env(map[string]string{"XDG_CACHE_HOME": "/c/cache", "HOME": "/h"}))
	if code != 0 || got != "/c/cache/nevr-runtime-work" {
		t.Fatalf("root %q code %d %q, want /c/cache/nevr-runtime-work", got, code, stderr)
	}
	if got, _, _ := rootOf(t, []string{"x"}, env(map[string]string{"HOME": "/h"})); got != "/h/.cache/nevr-runtime-work" {
		t.Errorf("root %q, want /h/.cache/nevr-runtime-work", got)
	}
}

// With no root to name at all the gate fails and the message names the variable that settles it.
func TestWorkRootFailsNamingTheVariableWithNoRootToName(t *testing.T) {
	_, code, stderr := rootOf(t, []string{"x"}, env(nil))
	if code != buildgate.ExitNoWorkRoot || !strings.Contains(stderr, "NEVR_RUNTIME_WORK_ROOT") {
		t.Fatalf("code %d %q", code, stderr)
	}
}
