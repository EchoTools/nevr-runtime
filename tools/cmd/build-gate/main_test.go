package main

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/buildgate"
)

func env(m map[string]string) func(string) string { return func(k string) string { return m[k] } }

func TestRunPassesTheCommandAndTheWorkRoot(t *testing.T) {
	var got buildgate.Options
	var argv []string
	code := run([]string{"-work-root", "/wr", "--", "cmake", "--build", "x"}, env(nil), &bytes.Buffer{},
		func(o buildgate.Options, a []string) int { got, argv = o, a; return 5 }, where{})
	if code != 5 || got.WorkRoot != "/wr" || strings.Join(argv, " ") != "cmake --build x" {
		t.Fatalf("code %d options %+v argv %v", code, got, argv)
	}
	// without the double dash too: the first word that is not a flag starts the command
	run([]string{"just", "build"}, env(map[string]string{"NEVR_RUNTIME_WORK_ROOT": "/envroot"}), &bytes.Buffer{},
		func(o buildgate.Options, a []string) int { got, argv = o, a; return 0 }, where{})
	if got.WorkRoot != "/envroot" || strings.Join(argv, " ") != "just build" {
		t.Fatalf("options %+v argv %v", got, argv)
	}
}

func TestRunWithNoWorkRootExitsWithItsOwnCode(t *testing.T) {
	var stderr bytes.Buffer
	// the old variable name alone is refused by runroot.WorkRoot, with the rename named
	code := run([]string{"x"}, env(map[string]string{"NEVR_WORK_ROOT": "/old"}), &stderr, nil, where{})
	if code != buildgate.ExitNoWorkRoot || !strings.Contains(stderr.String(), "NEVR_RUNTIME_WORK_ROOT") {
		t.Fatalf("code %d %q", code, stderr.String())
	}
}

func TestRunWithoutACommandIsUsage(t *testing.T) {
	var stderr bytes.Buffer
	if code := run(nil, env(nil), &stderr, nil, where{}); code != buildgate.ExitUsage || !strings.Contains(stderr.String(), "usage:") {
		t.Fatalf("code %d %q", code, stderr.String())
	}
	if code := run([]string{"-nosuchflag"}, env(nil), &bytes.Buffer{}, nil, where{}); code != buildgate.ExitUsage {
		t.Fatalf("bad flag: code %d", code)
	}
}

// dirMode is the mode of the directories a test makes.
const dirMode = 0o755

// checkout makes a git checkout named name under parent and returns it and the work root a gate started in or from it names:
// nevr-runtime-work beside it (the parent of the main checkout holds the work root).
func checkout(t *testing.T, parent, name string) (dir, root string) {
	t.Helper()
	dir = filepath.Join(parent, name)
	if err := os.MkdirAll(dir, dirMode); err != nil {
		t.Fatal(err)
	}
	if out, err := exec.Command("git", "-C", dir, "init", "-q").CombinedOutput(); err != nil {
		t.Fatalf("git init: %v %s", err, out)
	}
	real, err := filepath.EvalSymlinks(parent)
	if err != nil {
		t.Fatal(err)
	}
	return dir, filepath.Join(real, "nevr-runtime-work")
}

func rootOf(t *testing.T, args []string, at where, getenv func(string) string) (string, int, string) {
	t.Helper()
	var got buildgate.Options
	var stderr bytes.Buffer
	code := run(args, getenv, &stderr, func(o buildgate.Options, a []string) int { got = o; return 0 }, at)
	return got.WorkRoot, code, stderr.String()
}

// The work root comes from the checkout of the directory the gate runs in.
func TestWorkRootIsReadFromTheCheckoutOfTheCurrentDirectory(t *testing.T) {
	co, want := checkout(t, t.TempDir(), "nevr-runtime")
	got, code, stderr := rootOf(t, []string{"x"}, where{cwd: co}, env(nil))
	if code != 0 || got != want {
		t.Fatalf("root %q code %d %q, want %q", got, code, stderr, want)
	}
}

// Started from a directory that is in no checkout, the gate asks the checkout its own binary was built in.
func TestWorkRootIsReadFromTheBinarysCheckoutWhenTheCurrentDirectoryHasNone(t *testing.T) {
	co, want := checkout(t, t.TempDir(), "nevr-runtime")
	elsewhere := t.TempDir()
	exe := filepath.Join(co, "build", "go-tools", "build-gate")
	got, code, stderr := rootOf(t, []string{"x"}, where{cwd: elsewhere, exe: exe}, env(nil))
	if code != 0 || got != want {
		t.Fatalf("root %q code %d %q, want %q", got, code, stderr, want)
	}
	// ...and the directory's own checkout wins over the binary's when there is one.
	cwdCo, cwdWant := checkout(t, t.TempDir(), "other")
	if got, _, _ := rootOf(t, []string{"x"}, where{cwd: cwdCo, exe: exe}, env(nil)); got != cwdWant {
		t.Errorf("root %q, want the current directory's %q", got, cwdWant)
	}
}

// With no checkout anywhere the gate fails and the message names the variable that settles it.
func TestWorkRootFailsNamingTheVariableWithNoCheckoutAnywhere(t *testing.T) {
	none := t.TempDir()
	_, code, stderr := rootOf(t, []string{"x"}, where{cwd: none, exe: filepath.Join(none, "build", "go-tools", "build-gate")}, env(nil))
	if code != buildgate.ExitNoWorkRoot || !strings.Contains(stderr, "NEVR_RUNTIME_WORK_ROOT") {
		t.Fatalf("code %d %q", code, stderr)
	}
}
