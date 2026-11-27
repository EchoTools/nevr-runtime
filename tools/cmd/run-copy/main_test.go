package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

// File and directory modes of the files a test writes.
const (
	filePerm = 0o644
	dirPerm  = 0o755
)

func w(t *testing.T, p, c string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(p), dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte(c), filePerm); err != nil {
		t.Fatal(err)
	}
}

// nevrRoot is the nevr root inside the Wine prefix of a copy, relative to echovr/.
const nevrRoot = ".wineprefix/drive_c/users/u/AppData/Local/nevr/echovr"

// fixture: <work>/copy/echovr with echovr.exe, and <work>/install beside it.
func fixture(t *testing.T) (work, copyDir, src string) {
	t.Helper()
	work = t.TempDir()
	copyDir = filepath.Join(work, "game-copy")
	src = filepath.Join(work, "install")
	w(t, filepath.Join(copyDir, "echovr", "bin", "win10", "echovr.exe"), "x")
	w(t, filepath.Join(src, "f"), "x")
	return
}

// do runs the tool with -work-root given, so the work root is the flag's and no environment is read: getenv is empty.
func do(work, copyDir, src string) (int, string) {
	var o, e bytes.Buffer
	c := execute([]string{"-copy", copyDir, "-src", src, "-work-root", work}, testkit.Getenv(nil), &o, &e)
	return c, o.String() + e.String()
}

func TestGreenCopy(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	// a link to / leaves the copy: listed, not refused
	if err := os.Symlink("/", filepath.Join(c, "echovr", "z:")); err != nil {
		t.Fatal(err)
	}
	code, out := do(work, c, s)
	if code != 0 || !strings.Contains(out, "leaves-copy:") {
		t.Fatalf("%d %s", code, out)
	}
}

// Planted violations, one per refusal.
func TestPlantedViolationsAreRefused(t *testing.T) {
	t.Parallel()
	cases := map[string]func(t *testing.T, work, c, s string){
		"credentials": func(t *testing.T, _, c, _ string) {
			w(t, filepath.Join(c, "echovr", "x", ".credentials.json.bak"), "k")
		},
		"config": func(t *testing.T, _, c, _ string) { w(t, filepath.Join(c, "echovr", "_local", "config.yaml"), "k") },
		"plugin": func(t *testing.T, _, c, _ string) {
			w(t, filepath.Join(c, "echovr", "bin", "win10", "plugins", "p.dll"), "k")
		},
		"no exe": func(t *testing.T, _, c, _ string) {
			os.Remove(filepath.Join(c, "echovr", "bin", "win10", "echovr.exe"))
		},
		"nevr root config": func(t *testing.T, _, c, _ string) {
			w(t, filepath.Join(c, "echovr", nevrRoot, "config.yaml"), "k")
		},
		"nevr root credentials": func(t *testing.T, _, c, _ string) {
			w(t, filepath.Join(c, "echovr", nevrRoot, ".credentials.json"), "k")
		},
		"link into install": func(t *testing.T, _, c, s string) {
			if err := os.Symlink(filepath.Join(s, "f"), filepath.Join(c, "echovr", "content")); err != nil {
				t.Fatal(err)
			}
		},
	}
	for name, plant := range cases {
		work, c, s := fixture(t)
		plant(t, work, c, s)
		if code, out := do(work, c, s); code != 1 || !strings.Contains(out, "refused:") {
			t.Errorf("%s: code %d: %s", name, code, out)
		}
	}
}

func TestCopyOutsideWorkRootIsRefused(t *testing.T) {
	t.Parallel()
	_, c, s := fixture(t)
	if code, out := do(t.TempDir(), c, s); code != 1 || !strings.Contains(out, "work root") {
		t.Fatalf("%d %s", code, out)
	}
}

// Without -work-root the work root is the NEVR_RUNTIME_WORK_ROOT the tool is given (runlog.WorkRoot(getenv)). The test gives
// that through testkit.Env, so it can run in parallel: no test sets the process environment, and the tool reads none.
func TestWithoutTheFlagTheWorkRootIsTheRuntimeWorkRootVariable(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	inWork := testkit.Getenv(testkit.Env(t, "NEVR_RUNTIME_WORK_ROOT="+work))
	var o, e bytes.Buffer
	if code := execute([]string{"-copy", c, "-src", s}, inWork, &o, &e); code != 0 {
		t.Fatalf("a copy under $NEVR_RUNTIME_WORK_ROOT: code %d: %s%s", code, o.String(), e.String())
	}
	outside := testkit.Getenv(testkit.Env(t, "NEVR_RUNTIME_WORK_ROOT="+t.TempDir()))
	var o2, e2 bytes.Buffer
	if code := execute([]string{"-copy", c, "-src", s}, outside, &o2, &e2); code != 1 || !strings.Contains(o2.String()+e2.String(), "work root") {
		t.Fatalf("a copy outside $NEVR_RUNTIME_WORK_ROOT: code %d: %s%s", code, o2.String(), e2.String())
	}
}

func TestBadFlag(t *testing.T) {
	t.Parallel()
	var o, e bytes.Buffer
	if execute(nil, testkit.Getenv(nil), &o, &e) != exitUsage {
		t.Fatal("want 2")
	}
}

// Planted: the same link into the install, with -src and -copy given as relative paths. Not parallel: t.Chdir forbids
// t.Parallel.
func TestPlantedLinkIntoInstallWithRelativeSrcIsRefused(t *testing.T) {
	work, c, s := fixture(t)
	if err := os.Symlink(filepath.Join(s, "f"), filepath.Join(c, "echovr", "content")); err != nil {
		t.Fatal(err)
	}
	t.Chdir(work)
	var o, e bytes.Buffer
	code := execute([]string{"-copy", "game-copy", "-src", "install", "-work-root", work}, testkit.Getenv(nil), &o, &e)
	if code != 1 || !strings.Contains(o.String(), "resolves into the install") {
		t.Fatalf("%d %s%s", code, o.String(), e.String())
	}
}

// Planted violation of the logging rule: a run that leaves no record in the tools log fails here. The run is the real
// command through its own entry point, on a state directory of the test's own.
func TestARunIsRecordedInTheToolsLog(t *testing.T) {
	t.Parallel()
	env := testkit.Env(t)
	work, c, s := fixture(t)
	args := []string{"-copy", c, "-src", s, "-work-root", work}
	var o, e bytes.Buffer
	code := run(args, testkit.Getenv(env), &o, &e)
	if code != 0 {
		t.Fatalf("exit %d: %s%s", code, o.String(), e.String())
	}
	testkit.RequireRunRecorded(t, env, "run-copy", code, args)
}

// run hands its getenv to execute: a run with no -work-root reads the work root from the NEVR_RUNTIME_WORK_ROOT it is given. The
// other run test passes -work-root, so it would not notice a run that drops the getenv.
func TestRunReadsTheWorkRootItIsGiven(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	env := testkit.Env(t, "NEVR_RUNTIME_WORK_ROOT="+work)
	var o, e bytes.Buffer
	if code := run([]string{"-copy", c, "-src", s}, testkit.Getenv(env), &o, &e); code != 0 {
		t.Fatalf("a copy under the given NEVR_RUNTIME_WORK_ROOT through run: code %d: %s%s", code, o.String(), e.String())
	}
}

// Planted: without -src the link check cannot run, so the copy is refused and the missing flag is named, even when a link
// into the install is present.
func TestPlantedMissingSrcIsRefusedNamingTheFlag(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	if err := os.Symlink(filepath.Join(s, "f"), filepath.Join(c, "echovr", "content")); err != nil {
		t.Fatal(err)
	}
	var o, e bytes.Buffer
	code := execute([]string{"-copy", c, "-work-root", work}, testkit.Getenv(nil), &o, &e)
	if code != exitUsage || !strings.Contains(e.String(), "-src is required") {
		t.Fatalf("%d %s%s", code, o.String(), e.String())
	}
}

// Planted: a directory that cannot be read could hold a sign-in file, so it is a finding and not a skipped subtree.
func TestPlantedUnreadableSubtreeIsAFinding(t *testing.T) {
	t.Parallel()
	if os.Geteuid() == 0 {
		t.Skip("root reads every directory")
	}
	work, c, s := fixture(t)
	hidden := filepath.Join(c, "echovr", "hidden")
	w(t, filepath.Join(hidden, ".credentials.json"), "k")
	if err := os.Chmod(hidden, 0); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { os.Chmod(hidden, dirPerm) })
	code, out := do(work, c, s)
	if code != 1 || !strings.Contains(out, "refused: unreadable") {
		t.Fatalf("%d %s", code, out)
	}
}

// A dangling link leads where its text says (#2918): a process that creates the file it names creates it there, so a link whose
// text lands in the install is refused, whatever the target's state.
func TestADanglingLinkWhoseTextLandsInTheInstallIsRefused(t *testing.T) {
	t.Parallel()
	cases := map[string]func(c, s string) (text, at string){
		"absolute text": func(c, s string) (string, string) {
			return filepath.Join(s, "not-there-yet"), filepath.Join(c, "echovr", "_local", "x.log")
		},
		"relative text": func(c, s string) (string, string) {
			// from <copy>/echovr/_local up to <work>, then into the install
			return filepath.Join("..", "..", "..", "install", "not-there-yet"), filepath.Join(c, "echovr", "_local", "x.log")
		},
		"through a link to an install directory": func(c, s string) (string, string) {
			if err := os.Symlink(s, filepath.Join(c, "echovr", "inst")); err != nil {
				t.Fatal(err)
			}
			return filepath.Join(c, "echovr", "inst", "not-there-yet"), filepath.Join(c, "echovr", "_local", "x.log")
		},
		"a chain of two dangling links": func(c, s string) (string, string) {
			if err := os.MkdirAll(filepath.Join(c, "echovr", "_local"), dirPerm); err != nil {
				t.Fatal(err)
			}
			if err := os.Symlink(filepath.Join(s, "not-there-yet"), filepath.Join(c, "echovr", "_local", "second")); err != nil {
				t.Fatal(err)
			}
			return filepath.Join(c, "echovr", "_local", "second"), filepath.Join(c, "echovr", "_local", "x.log")
		},
	}
	for name, plant := range cases {
		work, c, s := fixture(t)
		text, at := plant(c, s)
		if err := os.MkdirAll(filepath.Dir(at), dirPerm); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink(text, at); err != nil {
			t.Fatal(err)
		}
		if code, out := do(work, c, s); code != 1 || !strings.Contains(out, "resolves into the install") {
			t.Errorf("%s: code %d: %s", name, code, out)
		}
	}
}

func TestADanglingLinkThatLeadsOutsideTheCopyIsListedAndOneThatStaysInsideIsNot(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	outside := filepath.Join(work, "elsewhere", "missing")
	if err := os.Symlink(outside, filepath.Join(c, "echovr", "out")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("missing-inside", filepath.Join(c, "echovr", "in")); err != nil {
		t.Fatal(err)
	}
	code, out := do(work, c, s)
	if code != 0 || !strings.Contains(out, "leaves-copy: echovr/out -> "+outside) || strings.Contains(out, "echovr/in ->") {
		t.Fatalf("%d %s", code, out)
	}
}

func TestALinkLoopIsAFindingAndNotASkippedLink(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	if err := os.Symlink("b", filepath.Join(c, "echovr", "a")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("a", filepath.Join(c, "echovr", "b")); err != nil {
		t.Fatal(err)
	}
	if code, out := do(work, c, s); code != 1 || !strings.Contains(out, "unreadable link") {
		t.Fatalf("%d %s", code, out)
	}
}

// A Wine prefix's z: is a link to /, and a dangling link whose text goes through it, up and down into the install, lands in the
// install although its text never names the install's path from the copy (the reviewer's case of #2918).
func TestADanglingLinkThroughZColonAndUpIntoTheInstallIsRefused(t *testing.T) {
	t.Parallel()
	work, c, s := fixture(t)
	devices := filepath.Join(c, "echovr", ".wineprefix", "dosdevices")
	if err := os.MkdirAll(devices, dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("/", filepath.Join(devices, "z:")); err != nil {
		t.Fatal(err)
	}
	rel, err := filepath.Rel("/", filepath.Join(s, "not-there-yet"))
	if err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("z:/../"+rel, filepath.Join(devices, "x")); err != nil {
		t.Fatal(err)
	}
	if code, out := do(work, c, s); code != 1 || !strings.Contains(out, "resolves into the install") {
		t.Fatalf("%d %s", code, out)
	}
}
