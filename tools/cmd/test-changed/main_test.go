package main

import (
	"bytes"
	"context"
	"encoding/json"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"strconv"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
)

// seqEnv names the file every fake appends its call to, so a test sees the order across the three programs.
const seqEnv = "TEST_CHANGED_SEQ"

const (
	// failCode is the exit code a fake is told to return for the test that fails.
	failCode = 7
	// batchExit is the exit code a fake batch is told to return when it fails before it runs one of its binaries.
	batchExit = 3
	// componentACalls is how many calls a run of component a makes: build, seams, and one test-auth-unit call for both gtests.
	componentACalls = 3
	// componentATests is how many tests a run of component a makes: build, seams and the two gtest ids.
	componentATests = 4
)

// rcFile is the file in a fake's directory that holds the codes it is to return, one "<key>\t<code>" a line. A key is the
// whole argv, or, for test-auth-unit, "test-auth-unit <binary>" (that binary's result line: "omit" for none) and
// "exit test-auth-unit <binaries>" (the batch's own exit code).
const rcFile = "rc.tsv"

// omitted is the rcFile code that makes a fake write no result line for a binary.
const omitted = "omit"

// fakeTestAuthUnit is the justfile recipe a gtest batch runs.
const fakeTestAuthUnit = "test-auth-unit"

func fake(c *testkit.Call) int {
	line := c.Name + " " + strings.Join(c.Args, " ")
	env := lookup(c.Environ)
	if seq := env(seqEnv); seq != "" {
		if err := appendLine(seq, line); err != nil {
			return exitUsage
		}
	}
	if fifo := env(blockEnv); fifo != "" && c.Name == "just" && len(c.Args) == 1 && c.Args[0] == "build" {
		// The build waits until the test has cancelled the run: the run must then stop before the next test.
		in, err := os.Open(fifo)
		if err != nil {
			return exitUsage
		}
		io.ReadAll(in)
		in.Close()
	}
	c.Stdout.Write([]byte("fake " + line + "\n"))
	rows := codeRows(c.FakeDir)
	if c.Name == "just" && len(c.Args) > 0 && c.Args[0] == fakeTestAuthUnit {
		return gtestBatch(c.Args, rows, env(resultsEnv))
	}
	return codeOf(rows, strings.Join(c.Args, " "))
}

// gtestBatch plays test-auth-unit: one "<binary>\t<code>" line per binary to the results file, and the batch's exit code,
// which is the row for the whole batch when there is one and else 1 when any binary's code is not 0.
func gtestBatch(args []string, rows map[string]string, results string) int {
	nonzero := false
	for _, bin := range args[1:] {
		v, ok := rows[fakeTestAuthUnit+" "+bin]
		if ok && v == omitted {
			continue
		}
		n := codeOf(rows, fakeTestAuthUnit+" "+bin)
		if results != "" {
			if err := appendLine(results, bin+"\t"+strconv.Itoa(n)); err != nil {
				return exitUsage
			}
		}
		nonzero = nonzero || n != 0
	}
	batchKey := "exit " + strings.Join(args, " ")
	if _, ok := rows[batchKey]; ok {
		return codeOf(rows, batchKey)
	}
	if nonzero {
		return exitFailed
	}
	return 0
}

// codeRows reads the rcFile in dir: the key of each row, and its value.
func codeRows(dir string) map[string]string {
	rows := map[string]string{}
	data, _ := os.ReadFile(filepath.Join(dir, rcFile))
	for _, row := range strings.Split(string(data), "\n") {
		if key, v, ok := strings.Cut(row, "\t"); ok {
			rows[key] = v
		}
	}
	return rows
}

// codeOf is the exit code of key's row, 0 when there is none.
func codeOf(rows map[string]string, key string) int {
	n, _ := strconv.Atoi(rows[key])
	return n
}

// appendLine appends line and a newline to path.
func appendLine(path, line string) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_APPEND|os.O_CREATE, filePerm)
	if err != nil {
		return err
	}
	if _, err := f.WriteString(line + "\n"); err != nil {
		f.Close()
		return err
	}
	return f.Close()
}

func TestMain(m *testing.M) {
	testkit.Main(m, testkit.Fakes{"just": fake, "go": fake, "python3": fake})
}

// testMap is the fixture's map, schema 2: component a holds two gtests, and docs has no tests. writeMap writes it as the directory form.
// The lines the tests edit are whole lines of it (oldSrcLine, scannersLine), so an edit is one exact replacement.
const testMap = `{"schema": 2,
 "about": ["the fixture of tools/cmd/test-changed's tests"],
 "targets": {"build": ["just", "build"], "seams": ["python3", "tools/verify_host_seams.py", "build/{preset}"], "doc-paths": ["python3", "tools/verify_doc_paths.py"]},
 "scanners": [],
 "components": [
  {"name": "src/a", "dir": "src/a", "files": {"src/a/x.cpp": ["build", "gtest:test_a", "gtest:test_b", "seams"]}},
  {"name": "tools", "dir": "tools", "files": {"tools/y.py": ["pytest:test_y", "go:cmd/x"]}},
  {"name": "src/h", "dir": "src/h", "files": {"src/h/x.cpp": ["build", "gtest:test_h", "just:test-quest-foo", "just:test-android", "pytest:test_launch_client", "pytest:test_fast"]}},
  {"name": "src", "dir": "src", "files": {"src/old.cpp": ["gtest:test_old"]}},
  {"name": "docs", "dir": "docs", "none": {"docs/a.md": "no test reads it", "docs/notes.txt": "no test reads it"}}
 ]}
`

// oldSrcLine is the component of src/old.cpp, as testMap writes it (with its trailing comma and newline).
const oldSrcLine = `  {"name": "src", "dir": "src", "files": {"src/old.cpp": ["gtest:test_old"]}},` + "\n"

// schema2Map is testMap without the src component: src/old.cpp is then covered only by the map at the merge-base.
func schema2Map() string { return strings.Replace(testMap, oldSrcLine, "", 1) }

// schema2MapKeepingOld is schema2Map with test_old still tied to a file that stays (src/h/x.cpp): the test binary has a
// file left, so deleting src/old.cpp does not remove it.
func schema2MapKeepingOld() string {
	return strings.Replace(schema2Map(), `"src/h/x.cpp": ["build", "gtest:test_h"`, `"src/h/x.cpp": ["build", "gtest:test_old", "gtest:test_h"`, 1)
}

// shelfOf is a shelf with the ceiling of the owner's order and the given entries (id, reason pairs).
func shelfOf(entries ...[2]string) string {
	var parts []string
	for _, e := range entries {
		parts = append(parts, `{"id":"`+e[0]+`","reason":"`+e[1]+`","measured":"fixture","date":"2026-11-16"}`)
	}
	return `{"schema":1,"about":[],"ceiling_s":30,"entries":[` + strings.Join(parts, ",") + `]}`
}

type fixture struct {
	t    *testing.T
	dir  string
	env  []string
	seq  string
	fake map[string]*testkit.FakeCommand
}

func (f *fixture) git(args ...string) {
	f.t.Helper()
	cmd := exec.Command("git", args...)
	cmd.Dir, cmd.Env = f.dir, f.env
	if out, err := cmd.CombinedOutput(); err != nil {
		f.t.Fatalf("git %s: %v\n%s", strings.Join(args, " "), err, out)
	}
}

func (f *fixture) write(rel, text string) {
	f.t.Helper()
	p := filepath.Join(f.dir, rel)
	if err := os.MkdirAll(filepath.Dir(p), dirPerm); err != nil {
		f.t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte(text), filePerm); err != nil {
		f.t.Fatal(err)
	}
}

// shelve replaces the shelf in the base: origin/main moves to a commit that holds it, so the change a test makes is only its own.
func (f *fixture) shelve(text string) {
	f.t.Helper()
	f.write("tools/test_shelf.json", text)
	f.commit("shelf")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
}

func (f *fixture) commit(msg string) {
	f.t.Helper()
	f.git("add", "-A")
	f.git("commit", "-q", "-m", msg)
}

// rows writes the fake just's rcFile: one row a line.
func (f *fixture) rows(lines ...string) {
	f.t.Helper()
	text := strings.Join(lines, "\n") + "\n"
	if err := os.WriteFile(filepath.Join(f.fake["just"].Dir(), rcFile), []byte(text), filePerm); err != nil {
		f.t.Fatal(err)
	}
}

// resultsDir is the directory a run's results files go in: below NEVR_RUNTIME_WORK_ROOT of the fixture's environment.
func (f *fixture) resultsDir() string {
	return filepath.Join(testkit.Getenv(f.env)("NEVR_RUNTIME_WORK_ROOT"), testRunsDir, tool)
}

// newFixture is a checkout whose origin/main is a commit holding the map and one file of each component, with the
// three programs the map's tests start replaced by fakes.
func newFixture(t *testing.T) *fixture {
	t.Helper()
	f := &fixture{t: t, dir: filepath.Join(t.TempDir(), "repo"), fake: map[string]*testkit.FakeCommand{}}
	f.seq = filepath.Join(t.TempDir(), "seq")
	var dirs []string
	for _, name := range []string{"just", "go", "python3"} {
		f.fake[name] = testkit.Fake(t, name, "DISPLAY", "WAYLAND_DISPLAY", "PRESET", resultsEnv)
		dirs = append(dirs, f.fake[name].Dir())
	}
	// A results variable the caller's environment carries: no test but the gtest batch may see it.
	f.env = testkit.WithPath(testkit.Env(t, "DISPLAY=:99", "WAYLAND_DISPLAY=wayland-9", "PRESET=mingw-x", seqEnv+"="+f.seq, resultsEnv+"=/nonexistent/stale"), dirs...)
	if err := os.MkdirAll(f.dir, dirPerm); err != nil {
		t.Fatal(err)
	}
	f.git("init", "-q", "-b", "main")
	f.writeMap(testMap)
	f.write("tools/test_shelf.json", shelfOf())
	f.write("src/a/x.cpp", "x\n")
	f.write("src/old.cpp", "old\n")
	f.write("src/h/x.cpp", "h\n")
	f.write("tools/y.py", "y\n")
	f.write("docs/a.md", "a\n")
	f.commit("base")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("checkout", "-q", "-b", "branch")
	return f
}

// writeMap writes the map given as one JSON object (testMap's form) as the directory form, replacing the map there. A
// text that is not a map of schema 2 is written as the header, so the loader's refusal of it can be tested.
func (f *fixture) writeMap(text string) {
	f.t.Helper()
	var m testmap.Map
	files := map[string][]byte{testmap.HeaderFile: []byte(text)}
	if err := json.Unmarshal([]byte(text), &m); err == nil && m.Schema == testmap.Schema {
		var err error
		if files, err = testmap.Encode(&m); err != nil {
			f.t.Fatal(err)
		}
	}
	if err := testmap.Write(filepath.Join(f.dir, filepath.FromSlash(testmap.DefaultPath)), files); err != nil {
		f.t.Fatal(err)
	}
}

// noWine is the recipe the machinery tests treat as Wine-bound: no id of the fixture runs through it, so their fake gtest
// ids are started. The selection test of the Wine skip calls run itself, with the real recipe.
var noWine = []string{"just", "no-such-recipe"}

func (f *fixture) run(args ...string) (int, string, string) {
	f.t.Helper()
	var out, errb bytes.Buffer
	code := runSkippingWine(noWine, context.Background(), append([]string{"-repo", f.dir}, args...), f.env, &out, &errb)
	return code, out.String(), errb.String()
}

func (f *fixture) calls() []string {
	f.t.Helper()
	data, err := os.ReadFile(f.seq)
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		f.t.Fatal(err)
	}
	return strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
}

// testEnds is the test ids and exit codes of the run's test_end records, as "<id>=<exit>", in the order written.
func (f *fixture) testEnds() []string {
	f.t.Helper()
	var ends []string
	for _, r := range testkit.RunLogRecords(f.t, f.env, tool) {
		if r["event"] == "test_end" {
			ends = append(ends, r["test"].(string)+"="+strconv.Itoa(int(r["exit"].(float64))))
		}
	}
	return ends
}

// batchCall is the one call of the fake just that ran test-auth-unit, with its environment.
func (f *fixture) batchCall() (testkit.Record, bool) {
	f.t.Helper()
	for _, c := range f.fake["just"].Calls(f.t) {
		if len(c.Args) > 0 && c.Args[0] == fakeTestAuthUnit {
			return c, true
		}
	}
	return testkit.Record{}, false
}

func TestRunsTheUnionOfTheChangedComponentsTestsInOrderWithoutTheDisplay(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	f.write("tools/y.py", "y2\n") // uncommitted: the diff against the merge-base includes the working tree
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := []string{
		"just build",
		"python3 tools/verify_host_seams.py build/mingw-x",
		"just test-auth-unit test_a test_b",
		"go -C tools test -count=1 -timeout 30s ./cmd/x",
		"python3 tools/run_tool_tests.py tools/tests/test_y.py",
	}
	if got := f.calls(); !reflect.DeepEqual(got, want) {
		t.Errorf("calls = %q\nwant %q", got, want)
	}
	for _, name := range []string{"just", "go", "python3"} {
		for _, c := range f.fake[name].Calls(t) {
			if _, ok := c.Env["DISPLAY"]; ok {
				t.Errorf("%s %q was started with DISPLAY", name, c.Args)
			}
			if _, ok := c.Env["WAYLAND_DISPLAY"]; ok {
				t.Errorf("%s %q was started with WAYLAND_DISPLAY", name, c.Args)
			}
			if c.Env["PRESET"] != "mingw-x" {
				t.Errorf("%s %q: PRESET = %q, want mingw-x", name, c.Args, c.Env["PRESET"])
			}
			if c.Dir != f.dir {
				t.Errorf("%s %q ran in %s, want the checkout %s", name, c.Args, c.Dir, f.dir)
			}
			// Only the gtest batch gets the results file; the stale one the caller's environment carries reaches no test.
			if len(c.Args) > 0 && c.Args[0] == fakeTestAuthUnit {
				if !strings.HasPrefix(c.Env[resultsEnv], f.resultsDir()+string(filepath.Separator)) {
					t.Errorf("batch %q: %s = %q, want a file under %s", c.Args, resultsEnv, c.Env[resultsEnv], f.resultsDir())
				}
			} else if c.Env[resultsEnv] != "" {
				t.Errorf("%s %q was started with %s=%q", name, c.Args, resultsEnv, c.Env[resultsEnv])
			}
		}
	}
	for _, line := range []string{"src/a/x.cpp -> src/a : ", "tools/y.py -> tools : ", "gtest:test_a exit 0", "gtest:test_b exit 0", "6 test(s): all passed"} {
		if !strings.Contains(out, line) {
			t.Errorf("output lacks %q:\n%s", line, out)
		}
	}
	want2 := []string{"build=0", "seams=0", "gtest:test_a=0", "gtest:test_b=0", "go:cmd/x=0", "pytest:test_y=0"}
	if got := f.testEnds(); !reflect.DeepEqual(got, want2) {
		t.Errorf("test_end records = %q, want %q", got, want2)
	}
}

func TestGTestIdsRunAsOneCallAndEachGetsItsOwnResult(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.rows("test-auth-unit test_b\t" + strconv.Itoa(failCode))
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	code, out, errs := f.run()
	if code != exitFailed {
		t.Fatalf("exit %d, want %d\n%s\n%s", code, exitFailed, out, errs)
	}
	var batches []string
	for _, c := range f.calls() {
		if strings.HasPrefix(c, "just test-auth-unit") {
			batches = append(batches, c)
		}
	}
	if want := []string{"just test-auth-unit test_a test_b"}; !reflect.DeepEqual(batches, want) {
		t.Errorf("gtest calls = %q, want one call with both names %q", batches, want)
	}
	for _, line := range []string{"gtest:test_a exit 0", "gtest:test_b exit " + strconv.Itoa(failCode), "4 test(s): 3 passed, 1 failed: gtest:test_b (exit " + strconv.Itoa(failCode) + ")"} {
		if !strings.Contains(out, line) {
			t.Errorf("output lacks %q:\n%s", line, out)
		}
	}
	want := []string{"build=0", "seams=0", "gtest:test_a=0", "gtest:test_b=" + strconv.Itoa(failCode)}
	if got := f.testEnds(); !reflect.DeepEqual(got, want) {
		t.Errorf("test_end records = %q, want %q", got, want)
	}
	c, ok := f.batchCall()
	if !ok {
		t.Fatal("no batch call recorded")
	}
	kept, err := os.ReadFile(c.Env[resultsEnv])
	if err != nil {
		t.Fatalf("the results file is not kept: %v", err)
	}
	if want := "test_a\t0\ntest_b\t" + strconv.Itoa(failCode) + "\n"; string(kept) != want {
		t.Errorf("results file = %q, want %q", kept, want)
	}
}

func TestAGTestWithNoResultGetsTheBatchesCode(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name string
		rows []string
		exit int
		note string
		want int
	}{
		{
			name: "the batch failed before it ran the binary",
			rows: []string{"test-auth-unit test_b\t" + omitted, "exit test-auth-unit test_a test_b\t" + strconv.Itoa(batchExit)},
			exit: exitFailed,
			note: "(no result: the batch exited " + strconv.Itoa(batchExit) + " before running it)",
			want: batchExit,
		},
		{
			name: "the batch exited 0 without a line for the binary",
			rows: []string{"test-auth-unit test_b\t" + omitted},
			exit: exitFailed,
			note: "(no result: the batch exited 0 before running it)",
			want: exitFailed,
		},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			t.Parallel()
			f := newFixture(t)
			f.rows(tc.rows...)
			f.write("src/a/x.cpp", "x2\n")
			f.commit("change a")
			code, out, errs := f.run()
			if code != tc.exit {
				t.Fatalf("exit %d, want %d\n%s\n%s", code, tc.exit, out, errs)
			}
			line := "gtest:test_b exit " + strconv.Itoa(tc.want) + " " + tc.note
			if !strings.Contains(out, line) {
				t.Errorf("output lacks %q:\n%s", line, out)
			}
			if !strings.Contains(out, "gtest:test_a exit 0\n") {
				t.Errorf("the binary with a result is not reported as passed:\n%s", out)
			}
			var found bool
			for _, r := range testkit.RunLogRecords(t, f.env, tool) {
				if r["event"] == "test_end" && r["test"] == "gtest:test_b" {
					found = true
					if r["note"] != tc.note || int(r["exit"].(float64)) != tc.want {
						t.Errorf("test_end of gtest:test_b = %v, want exit %d note %q", r, tc.want, tc.note)
					}
				}
			}
			if !found {
				t.Error("no test_end record for gtest:test_b")
			}
		})
	}
}

func TestAFailedTestFailsTheRunAndTheRestStillRun(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.rows("test-auth-unit test_a\t" + strconv.Itoa(failCode))
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	code, out, _ := f.run()
	if code != exitFailed {
		t.Fatalf("exit %d, want %d\n%s", code, exitFailed, out)
	}
	if got := len(f.calls()); got != componentACalls {
		t.Errorf("%d calls, want all %d of component a: %q", got, componentACalls, f.calls())
	}
	for _, line := range []string{"gtest:test_a exit " + strconv.Itoa(failCode), strconv.Itoa(componentATests) + " test(s): 3 passed, 1 failed: gtest:test_a (exit " + strconv.Itoa(failCode) + ")"} {
		if !strings.Contains(out, line) {
			t.Errorf("output lacks %q:\n%s", line, out)
		}
	}
}

func TestAPathTheMapDoesNotCoverFailsBeforeAnythingRuns(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.write("src/b/new.cpp", "new\n")
	f.commit("change a, add b")
	code, out, errs := f.run()
	if code != exitUncovered {
		t.Fatalf("exit %d, want %d\n%s\n%s", code, exitUncovered, out, errs)
	}
	if !strings.Contains(errs, "FAIL src/b/new.cpp is not in tools/test_map: run just test-map and commit the map it writes") {
		t.Errorf("stderr does not name the path and the fix:\n%s", errs)
	}
	if c := f.calls(); len(c) != 0 {
		t.Errorf("tests ran although the map does not cover a path: %q", c)
	}
	var found bool
	for _, r := range testkit.RunLogRecords(t, f.env, tool) {
		found = found || r["event"] == "uncovered"
	}
	if !found {
		t.Error("no uncovered record in the run log")
	}
}

func TestAGitMoveBetweenComponentsRunsBothComponentsTests(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.git("mv", "src/old.cpp", "src/a/moved.cpp")
	m := strings.Replace(schema2Map(), `"src/a/x.cpp": ["build", "gtest:test_a", "gtest:test_b", "seams"]`,
		`"src/a/x.cpp": ["build", "gtest:test_a", "gtest:test_b", "seams"], "src/a/moved.cpp": ["gtest:test_c"]`, 1)
	f.writeMap(strings.Replace(m, `"src/h/x.cpp": ["build", "gtest:test_h"`, `"src/h/x.cpp": ["build", "gtest:test_old", "gtest:test_h"`, 1))
	f.commit("move old.cpp into component a")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	// Without --no-renames git shows only the new name, and test_old would not run.
	var batch string
	for _, c := range f.calls() {
		if strings.HasPrefix(c, "just test-auth-unit") {
			batch = c
		}
	}
	for _, name := range []string{"test_c", "test_old"} {
		if !strings.Contains(" "+batch+" ", " "+name+" ") {
			t.Errorf("the gtest batch %q lacks %s: the old path's component was not run", batch, name)
		}
	}
	if !strings.Contains(out, "src/old.cpp -> src : gtest:test_old (deleted: looked up in the map at the merge-base)") {
		t.Errorf("output lacks the deleted path's line:\n%s", out)
	}
}

func TestADeletedPathIsLookedUpInTheMapAtTheMergeBase(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	if err := os.Remove(filepath.Join(f.dir, "src/old.cpp")); err != nil {
		t.Fatal(err)
	}
	f.writeMap(schema2MapKeepingOld())
	f.commit("drop old.cpp and its entry")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if want := []string{"just test-auth-unit test_old", "go -C tools test -count=1 -timeout 30s ./internal/testmap"}; !reflect.DeepEqual(f.calls(), want) {
		t.Errorf("calls = %q, want %q", f.calls(), want)
	}
	if !strings.Contains(out, "(deleted: looked up in the map at the merge-base)") {
		t.Errorf("output does not say the deleted path came from the base map:\n%s", out)
	}
}

func TestNoChangeAndANoTestComponentRunNothing(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	code, out, _ := f.run()
	if code != 0 || !strings.Contains(out, "nothing to run") {
		t.Errorf("no change: exit %d\n%s", code, out)
	}
	f.write("docs/notes.txt", "n\n")
	f.commit("docs")
	code, out, _ = f.run()
	if code != 0 || !strings.Contains(out, "docs/notes.txt -> docs : no tests of its own: no test reads it") || !strings.Contains(out, "no tests to run") {
		t.Errorf("docs only: exit %d\n%s", code, out)
	}
	if c := f.calls(); len(c) != 0 {
		t.Errorf("tests ran: %q", c)
	}
}

func TestAScannerAddsItsTestsToEveryPathItMatches(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	m := strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "doc-scan", "globs": ["docs/**"], "tests": ["go:cmd/doc"]}]`, 1)
	f.writeMap(m)
	f.commit("the map with a scanner")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("docs/notes.txt", "n\n")
	f.commit("docs")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if want := []string{"go -C tools test -count=1 -timeout 30s ./cmd/doc"}; !reflect.DeepEqual(f.calls(), want) {
		t.Errorf("calls = %q, want %q", f.calls(), want)
	}
	if !strings.Contains(out, "docs/notes.txt -> docs : no tests of its own: no test reads it ; scanners doc-scan: go:cmd/doc") {
		t.Errorf("output does not name the scanner and its test:\n%s", out)
	}
}

func TestAScannerOnAFileWithItsOwnTestsKeepsBothAndNamesWhatItAdds(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name    string
		tests   string
		calls   []string
		newPart string
	}{
		{
			name:    "the scanner adds a test",
			tests:   `"go:cmd/doc"`,
			calls:   []string{"just build", "python3 tools/verify_host_seams.py build/mingw-x", "just test-auth-unit test_a test_b", "go -C tools test -count=1 -timeout 30s ./cmd/doc"},
			newPart: "go:cmd/doc",
		},
		{
			name:    "the scanner adds nothing the file does not already have",
			tests:   `"build"`,
			calls:   []string{"just build", "python3 tools/verify_host_seams.py build/mingw-x", "just test-auth-unit test_a test_b"},
			newPart: "no new tests",
		},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			t.Parallel()
			f := newFixture(t)
			m := strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "a-scan", "globs": ["src/a/**"], "tests": [`+tc.tests+`]}]`, 1)
			f.writeMap(m)
			f.commit("the map with a scanner on component a")
			f.git("update-ref", "refs/remotes/origin/main", "HEAD")
			f.write("src/a/x.cpp", "x2\n")
			f.commit("change a")
			code, out, errs := f.run()
			if code != 0 {
				t.Fatalf("exit %d\n%s\n%s", code, out, errs)
			}
			if got := f.calls(); !reflect.DeepEqual(got, tc.calls) {
				t.Errorf("calls = %q, want %q", got, tc.calls)
			}
			line := "src/a/x.cpp -> src/a : build seams gtest:test_a gtest:test_b ; scanners a-scan: " + tc.newPart
			if !strings.Contains(out, line) {
				t.Errorf("output lacks %q:\n%s", line, out)
			}
		})
	}
}

// blockEnv names a fifo the fake just build reads until the test opens it for writing.
const blockEnv = "TEST_CHANGED_BLOCK_BUILD"

func TestAnInterruptBetweenTwoTestsRunsNoLaterTest(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	fifo := testkit.Fifo(t)
	f.env = append(append([]string(nil), f.env...), blockEnv+"="+fifo)
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	type finished struct {
		code      int
		out, errb string
	}
	done := make(chan finished, 1)
	go func() {
		var out, errb bytes.Buffer
		code := runSkippingWine(noWine, ctx, []string{"-repo", f.dir}, f.env, &out, &errb)
		done <- finished{code, out.String(), errb.String()}
	}()
	testkit.WaitFor(t, "the build to start", func() bool {
		data, _ := os.ReadFile(f.seq)
		return strings.Contains(string(data), "just build")
	})
	cancel()
	w, err := os.OpenFile(fifo, os.O_WRONLY, 0)
	if err != nil {
		t.Fatal(err)
	}
	w.Close()
	res := <-done
	if res.code != exitInterrupted {
		t.Fatalf("exit %d, want %d\n%s\n%s", res.code, exitInterrupted, res.out, res.errb)
	}
	// The build ran (1 test), so 3 of the 4 are not run: the count is what is left, not the whole plan.
	if want := "interrupted before seams; 3 test(s) not run"; !strings.Contains(res.errb, want) {
		t.Errorf("stderr lacks %q:\n%s", want, res.errb)
	}
	if got := f.calls(); !reflect.DeepEqual(got, []string{"just build"}) {
		t.Errorf("calls = %q, want only the build", got)
	}
	if got := f.testEnds(); !reflect.DeepEqual(got, []string{"build=0"}) {
		t.Errorf("test_end records = %q, want only build=0", got)
	}
}

func TestAnInterruptBeforeTheFirstTestRunsNothing(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	var out, errb bytes.Buffer
	code := runSkippingWine(noWine, ctx, []string{"-repo", f.dir}, f.env, &out, &errb)
	if code != exitInterrupted {
		t.Fatalf("exit %d, want %d\n%s\n%s", code, exitInterrupted, out.String(), errb.String())
	}
	if want := "interrupted before build; 4 test(s) not run"; !strings.Contains(errb.String(), want) {
		t.Errorf("stderr lacks %q:\n%s", want, errb.String())
	}
	if c := f.calls(); len(c) != 0 {
		t.Errorf("tests ran after the interrupt: %q", c)
	}
}

func TestReadResultsTakesOneExitCodePerBinaryAndRefusesOtherLines(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	good := filepath.Join(dir, "good.tsv")
	if err := os.WriteFile(good, []byte("test_a\t0\ntest_b\t"+strconv.Itoa(failCode)+"\n"), filePerm); err != nil {
		t.Fatal(err)
	}
	got, err := readResults(good)
	if err != nil || !reflect.DeepEqual(got, map[string]int{"test_a": 0, "test_b": failCode}) {
		t.Errorf("readResults(good) = %v, %v", got, err)
	}
	// Each bad file has one good line, then a line that is not a result: no tab, a code that is not a number, no binary.
	for _, bad := range []string{"not a result", "test_a\tzero", "\t0"} {
		file := filepath.Join(dir, "bad.tsv")
		if err := os.WriteFile(file, []byte("test_a\t0\n"+bad+"\n"), filePerm); err != nil {
			t.Fatal(err)
		}
		got, err := readResults(file)
		if err == nil {
			t.Errorf("the line %q was read without an error", bad)
		}
		if !reflect.DeepEqual(got, map[string]int{"test_a": 0}) {
			t.Errorf("readResults kept %v for the line %q, want the lines before it", got, bad)
		}
	}
	if _, err := readResults(filepath.Join(dir, "missing.tsv")); err == nil {
		t.Error("a results file that does not exist was read without an error")
	}
}

func TestDryRunPrintsThePlanAndRunsNothing(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	code, out, _ := f.run("-n", "-preset", "mingw-dev")
	if code != 0 || !strings.Contains(out, "4 test(s), in this order: build seams gtest:test_a gtest:test_b") || !strings.Contains(out, "-n: nothing run") {
		t.Errorf("exit %d\n%s", code, out)
	}
	if c := f.calls(); len(c) != 0 {
		t.Errorf("-n ran tests: %q", c)
	}
	if _, err := os.Stat(f.resultsDir()); !os.IsNotExist(err) {
		t.Errorf("-n made a results directory: %v", err)
	}
}

func TestABrokenMapOrABaseThatIsNotThereIsAUsageError(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.writeMap(`{"schema": 3}`)
	if code, _, errs := f.run(); code != exitUsage || !strings.Contains(errs, "FAIL") {
		t.Errorf("broken map: exit %d, stderr %s", code, errs)
	}
	f.writeMap(testMap)
	if code, _, errs := f.run("-base", "origin/nothing"); code != exitUsage || !strings.Contains(errs, "git merge-base origin/nothing HEAD") {
		t.Errorf("missing base: exit %d, stderr %s", code, errs)
	}
}

// heavyChange makes the change of src/h/x.cpp, whose tests are one unit gtest, one unit pytest and four heavy ids.
func heavyChange(f *fixture) {
	f.write("src/h/x.cpp", "h2\n")
	f.commit("change h")
}

func TestALandSkipsTheHeavyTestsAndListsEachWithItsTimeAndReason(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	heavyChange(f)
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := []string{
		"just build",
		"just test-auth-unit test_h",
		"python3 tools/run_tool_tests.py tools/tests/test_fast.py",
	}
	if got := f.calls(); !reflect.DeepEqual(got, want) {
		t.Errorf("calls = %q\nwant %q", got, want)
	}
	for _, line := range []string{
		"skipped heavy just:test-android (no run time kept): it builds and runs the Android or Quest toolchain",
		"skipped heavy just:test-quest-foo (no run time kept): it builds and runs the Android or Quest toolchain",
		"skipped heavy pytest:test_launch_client (fastest run 31 s): its fastest recorded run is over the 10 s bound of a land test",
	} {
		if !strings.Contains(out, line) {
			t.Errorf("output lacks %q:\n%s", line, out)
		}
	}
	if !strings.Contains(out, "3 test(s), in this order: build gtest:test_h pytest:test_fast") {
		t.Errorf("the plan line names a heavy test or is missing:\n%s", out)
	}
	skipped := 0
	for _, r := range testkit.RunLogRecords(t, f.env, tool) {
		if r["event"] == "skipped_heavy" {
			skipped++
		}
	}
	if skipped != 3 {
		t.Errorf("the run log has %d skipped_heavy records, want 3", skipped)
	}
}

func TestTheHeavyFlagRunsTheHeavyTestsToo(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	heavyChange(f)
	code, out, errs := f.run("-heavy")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := []string{
		"just build",
		"just test-auth-unit test_h",
		"just test-android",
		"just test-quest-foo",
		"python3 tools/run_tool_tests.py tools/tests/test_fast.py tools/tests/test_launch_client.py",
	}
	if got := f.calls(); !reflect.DeepEqual(got, want) {
		t.Errorf("calls = %q\nwant %q", got, want)
	}
	if strings.Contains(out, "skipped heavy") {
		t.Errorf("-heavy skipped a test:\n%s", out)
	}
}

func TestADryRunNamesTheSkippedHeavyTestsAndRunsNothing(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	heavyChange(f)
	code, out, _ := f.run("-n")
	if code != 0 || !strings.Contains(out, "skipped heavy just:test-android") {
		t.Errorf("exit %d, output:\n%s", code, out)
	}
	if got := f.calls(); len(got) != 0 {
		t.Errorf("-n ran %q", got)
	}
}

func TestAShelvedTestIsNotRunAndSaysWhy(t *testing.T) {
	f := newFixture(t)
	f.shelve(shelfOf([2]string{"gtest:test_b", "slow: 41 s"},
		[2]string{"pytest:test_y", "median 59 s"}, [2]string{"target:seams", "226 s"}))
	f.write("src/a/x.cpp", "changed\n")
	f.write("tools/y.py", "changed\n")
	f.commit("change")
	code, out, errb := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s%s", code, out, errb)
	}
	for _, want := range []string{"SHELVED gtest:test_b: not run: slow: 41 s (shelved 2026-11-16; tools/test_shelf.json)",
		"SHELVED pytest:test_y: not run: median 59 s", "SHELVED seams: not run: 226 s"} {
		if !strings.Contains(out, want) {
			t.Errorf("output lacks %q:\n%s", want, out)
		}
	}
	want := []string{"just build", "just test-auth-unit test_a", "go -C tools test -count=1 -timeout 30s ./cmd/x"}
	if !reflect.DeepEqual(f.calls(), want) {
		t.Errorf("calls = %q, want %q", f.calls(), want)
	}
}

func TestAGoTestRunsUnderTheCeilingAndWithoutItsShelvedTests(t *testing.T) {
	f := newFixture(t)
	f.shelve(shelfOf([2]string{"go:cmd/x#TestSlow", "41 s"}, [2]string{"go:cmd/x#TestAlsoSlow", "35 s"}))
	f.write("tools/y.py", "changed\n")
	f.commit("change")
	if code, out, errb := f.run(); code != 0 {
		t.Fatalf("exit %d\n%s%s", code, out, errb)
	}
	want := "go -C tools test -count=1 -timeout 30s -skip ^(TestAlsoSlow|TestSlow)$ ./cmd/x"
	if !containsString(f.calls(), want) {
		t.Errorf("calls = %q, want one to be %q", f.calls(), want)
	}
}

func TestABrokenShelfIsAUsageError(t *testing.T) {
	f := newFixture(t)
	f.shelve(`{"schema":1,"ceiling_s":0,"entries":[]}`)
	f.write("tools/y.py", "changed\n")
	f.commit("change")
	code, _, errb := f.run()
	if code != exitUsage || !strings.Contains(errb, "ceiling_s") {
		t.Errorf("exit %d, stderr %q: want %d naming ceiling_s", code, errb, exitUsage)
	}
}

// releaseBranch makes name one commit ahead of origin/main, as a release branch is ahead of the main it was cut from,
// and leaves HEAD on it.
func (f *fixture) releaseBranch(name string) {
	f.t.Helper()
	f.git("checkout", "-q", "-b", name, "origin/main")
	f.write("tools/y.py", "release\n")
	f.commit("release work")
}

// planBase is the base_ref of the run's last plan record: the ref the change was measured from ("" when there is none).
func (f *fixture) planBase() string {
	f.t.Helper()
	base := ""
	for _, r := range testkit.RunLogRecords(f.t, f.env, tool) {
		if r["event"] == "plan" {
			base, _ = r["base_ref"].(string)
		}
	}
	return base
}

func TestABranchCutFromOriginMainIsMeasuredFromOriginMain(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if got := f.planBase(); got != "origin/main" {
		t.Errorf("base_ref = %q, want origin/main", got)
	}
	if !strings.Contains(out, "src/a/x.cpp -> src/a") || strings.Contains(out, "tools/y.py ->") {
		t.Errorf("the change is not the branch's own commit:\n%s", out)
	}
}

func TestABranchCutFromAReleaseBranchIsMeasuredFromThatRelease(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.releaseBranch("release/x")
	f.git("checkout", "-q", "-b", "branch-r")
	f.write("src/a/x.cpp", "x2\n")
	f.commit("branch work")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if got := f.planBase(); got != "release/x" {
		t.Errorf("base_ref = %q, want release/x", got)
	}
	if !strings.Contains(out, "src/a/x.cpp -> src/a") {
		t.Errorf("the branch's own commit is not in the change:\n%s", out)
	}
	if strings.Contains(out, "tools/y.py ->") {
		t.Errorf("the release's commit is in the change:\n%s", out)
	}
}

func TestAnExplicitBaseWinsOverTheNearestCandidate(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.releaseBranch("release/x")
	f.git("checkout", "-q", "-b", "branch-r")
	f.write("src/a/x.cpp", "x2\n")
	f.commit("branch work")
	code, out, errs := f.run("-base", "origin/main")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if got := f.planBase(); got != "origin/main" {
		t.Errorf("base_ref = %q, want origin/main (the -base given)", got)
	}
	for _, line := range []string{"src/a/x.cpp -> src/a", "tools/y.py -> tools"} {
		if !strings.Contains(out, line) {
			t.Errorf("with -base origin/main the change lacks %q:\n%s", line, out)
		}
	}
}

func TestABranchRelatedToNoCandidateIsAUsageErrorThatNamesWhatWasTried(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.git("checkout", "-q", "--orphan", "unrelated")
	f.git("commit", "-q", "--allow-empty", "-m", "unrelated")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("checkout", "-q", "branch")
	code, _, errs := f.run()
	if code != exitUsage || !strings.Contains(errs, "tried origin/main") {
		t.Errorf("exit %d, stderr %q: want %d naming the refs tried (origin/main)", code, errs, exitUsage)
	}
}

func TestATieBetweenCandidatesGoesToTheFirstOfThem(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.git("branch", "release/x", "origin/main")
	f.write("src/a/x.cpp", "x2\n")
	f.commit("change a")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if got := f.planBase(); got != "origin/main" {
		t.Errorf("base_ref = %q, want origin/main (first of the tied candidates)", got)
	}
	if !strings.Contains(out, "tie") {
		t.Errorf("the base line does not say the choice was a tie:\n%s", out)
	}
}

func containsString(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}

// removalMap is testMap with a tools/tests component of two pytest files, a go package under tools/cmd/gone and a gtest
// whose files are two sources: the base the removal tests delete from.
const removalMap = `{"schema": 2,
 "about": ["the removal tests' map"],
 "targets": {"build": ["just", "build"]},
 "scanners": [],
 "components": [
  {"name": "tools/tests", "dir": "tools/tests", "files": {"tools/tests/test_gone.py": ["pytest:test_gone", "pytest:test_stays"], "tools/tests/test_stays.py": ["pytest:test_stays"]}},
  {"name": "tools/cmd/gone", "dir": "tools/cmd/gone", "files": {"tools/cmd/gone/main.go": ["go:cmd/gone", "pytest:test_stays"], "tools/cmd/gone/extra.go": ["go:cmd/gone"]}},
  {"name": "src/g", "dir": "src/g", "files": {"src/g/one.cpp": ["gtest:test_g", "pytest:test_stays"], "src/g/two.cpp": ["gtest:test_g"]}}
 ]}
`

// removalFixture is a checkout whose base holds removalMap and the files it names.
func removalFixture(t *testing.T) *fixture {
	t.Helper()
	f := newFixture(t)
	f.git("checkout", "-q", "main")
	f.writeMap(removalMap)
	for _, rel := range []string{"tools/tests/test_gone.py", "tools/tests/test_stays.py", "tools/cmd/gone/main.go", "tools/cmd/gone/extra.go", "src/g/one.cpp", "src/g/two.cpp"} {
		f.write(rel, "x\n")
	}
	f.commit("removal base")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("checkout", "-q", "branch")
	f.git("reset", "-q", "--hard", "main")
	return f
}

func (f *fixture) remove(rel string) {
	f.t.Helper()
	if err := os.Remove(filepath.Join(f.dir, rel)); err != nil {
		f.t.Fatal(err)
	}
}

func TestADeletedPytestFileIsNotRunAndTheRestOfThePlanIs(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("tools/tests/test_gone.py")
	f.commit("delete the pytest file")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := "REMOVED pytest:test_gone: its test file tools/tests/test_gone.py was deleted by this change; not run"
	if !strings.Contains(out, want) {
		t.Errorf("output lacks %q:\n%s", want, out)
	}
	for _, c := range f.calls() {
		if strings.Contains(c, "test_gone") {
			t.Errorf("the removed test was run: %q", c)
		}
	}
	if want := []string{"python3 tools/run_tool_tests.py tools/tests/test_stays.py"}; !reflect.DeepEqual(f.calls(), want) {
		t.Errorf("calls = %q, want %q", f.calls(), want)
	}
	removed := false
	for _, r := range testkit.RunLogRecords(t, f.env, tool) {
		removed = removed || (r["event"] == "removed" && r["test"] == "pytest:test_gone")
	}
	if !removed {
		t.Error("no removed record for pytest:test_gone in the run log")
	}
}

func TestADeletedNonTestPathStillPlansTheTestsOfItsComponent(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("src/g/one.cpp")
	f.commit("delete one source of the gtest")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if strings.Contains(out, "REMOVED") {
		t.Errorf("a test was removed though src/g/two.cpp is left:\n%s", out)
	}
	if want := []string{"just test-auth-unit test_g", "python3 tools/run_tool_tests.py tools/tests/test_stays.py"}; !reflect.DeepEqual(f.calls(), want) {
		t.Errorf("calls = %q, want %q", f.calls(), want)
	}
}

func TestAGTestWhoseEveryFileIsDeletedIsRemoved(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("src/g/one.cpp")
	f.remove("src/g/two.cpp")
	f.commit("delete the gtest's sources")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := "REMOVED gtest:test_g: every file the map ties to it (src/g/one.cpp, src/g/two.cpp) was deleted by this change; not run"
	if !strings.Contains(out, want) {
		t.Errorf("output lacks %q:\n%s", want, out)
	}
	for _, c := range f.calls() {
		if strings.Contains(c, "test_g") {
			t.Errorf("the removed gtest was run: %q", c)
		}
	}
}

func TestAGoPackageWhoseDirectoryIsDeletedIsRemoved(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("tools/cmd/gone/main.go")
	f.remove("tools/cmd/gone/extra.go")
	f.commit("delete the package")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	want := "REMOVED go:cmd/gone: its package directory tools/cmd/gone has no Go file left after this change; not run"
	if !strings.Contains(out, want) {
		t.Errorf("output lacks %q:\n%s", want, out)
	}
}

func TestAChangeWhoseEveryTestIsRemovedRunsNothingAndPasses(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("tools/cmd/gone/main.go")
	f.remove("tools/cmd/gone/extra.go")
	f.remove("src/g/one.cpp")
	f.remove("src/g/two.cpp")
	f.remove("tools/tests/test_gone.py")
	f.remove("tools/tests/test_stays.py")
	f.commit("delete everything")
	code, out, _ := f.run()
	if code != 0 || len(f.calls()) != 0 {
		t.Errorf("exit %d, calls %q\n%s", code, f.calls(), out)
	}
	if !strings.Contains(out, "every test of the change is removed, shelved or heavy") {
		t.Errorf("no summary line:\n%s", out)
	}
}

func TestAGoPackageThatKeepsAGoFileIsNotRemoved(t *testing.T) {
	t.Parallel()
	f := removalFixture(t)
	f.remove("tools/cmd/gone/main.go")
	f.commit("delete one file of the package")
	code, out, errs := f.run()
	if code != 0 || strings.Contains(out, "REMOVED") {
		t.Fatalf("exit %d, want 0 and no REMOVED line\n%s\n%s", code, out, errs)
	}
	if got := f.calls(); len(got) == 0 || got[0] != "go -C tools test -count=1 -timeout 30s ./cmd/gone" {
		t.Errorf("calls = %q: go:cmd/gone did not run", got)
	}
}

// A new pytest test file that the map has no row for is found from the tree: test-changed plans its test, with no map edit
// (#2881, acceptance 1). Red first: the map does not cover the path, so the run stops before it plans anything.
func TestANewPytestFileIsFoundFromTheTreeWithNoMapRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("tools/tests/test_new.py", "def test_new():\n    pass\n")
	f.commit("add a pytest test with no map row")
	code, out, errs := f.run("-n")
	if code != 0 || !strings.Contains(out, "pytest:test_new") {
		t.Errorf("exit %d, want the plan to name pytest:test_new\n%s\n%s", code, out, errs)
	}
	if strings.Contains(errs, "is not in") {
		t.Errorf("the new path is reported as not in the map:\n%s", errs)
	}
}

// A new file in discovery's scope that the map has no row for still runs the tests of every scanner whose globs match it: a
// scanner reads the file wherever it lives (testmap.Scanner), so a missing row cannot drop it (#2881, the walks cut). Red first:
// the path with no row plans discovery's tests only.
func TestAScannerStillReadsAFileDiscoveryFindsWithNoMapRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	m := strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "py-scan", "globs": ["tools/tests/**"], "tests": ["go:cmd/scan"]}, {"name": "elsewhere-scan", "globs": ["src/**"], "tests": ["go:cmd/elsewhere"]}]`, 1)
	f.writeMap(m)
	f.commit("the map with scanners")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("tools/tests/test_new_scanned.py", "def test_new_scanned():\n    pass\n")
	f.commit("add a pytest test with no map row")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	for _, want := range []string{"pytest:test_new_scanned", "go:cmd/scan"} {
		if !strings.Contains(plan, want) {
			t.Errorf("the planned tests %q do not hold %q:\n%s", plan, want, out)
		}
	}
	if !strings.Contains(out, "scanners py-scan") {
		t.Errorf("the output does not name the scanner:\n%s", out)
	}
	if strings.Contains(out, "go:cmd/elsewhere") {
		t.Errorf("a scanner whose globs do not match the path was planned:\n%s", out)
	}
}

// A new file that a fixed rule names (a file under tests/system/) is found from the tree with no map row: the plan holds the rule's
// test and the output says the path is not in the map (#2881). A new file under a directory no rule names still has no test.
func TestANewFileAFixedRuleNamesIsFoundFromTheTreeWithNoMapRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("tests/system/new_test.go", "package system\n")
	f.commit("add a system test with no map row")
	code, out, errs := f.run("-n")
	if code != 0 || !strings.Contains(out, "just:test-system-short") {
		t.Errorf("exit %d, want the plan to name just:test-system-short\n%s\n%s", code, out, errs)
	}
	if strings.Contains(errs, "is not in") {
		t.Errorf("the new path is reported as not in the map:\n%s", errs)
	}
	f.write("elsewhere/new.rs", "fn main() {}\n")
	f.commit("add a file no rule names")
	if code, _, errs := f.run("-n"); code != exitUncovered || !strings.Contains(errs, "elsewhere/new.rs is not in") {
		t.Errorf("exit %d, want %d naming elsewhere/new.rs\n%s", code, exitUncovered, errs)
	}
}

// A deleted file in discovery's scope selects what it selected, though the map has no row for it (the gone-path rule, #2881):
// tools/tests/test_fx.py is a fixture (it defines no test) that tools/tests/test_user.py imports, so at the merge-base the
// fixture is covered by pytest:test_user, and deleting it plans that test. Red first: a deleted path with no row is not in the map.
func TestADeletedFileDiscoveryCoveredSelectsWhatItSelectedAtTheBase(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.writeMap(strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "py-scan", "globs": ["tools/tests/**"], "tests": ["go:cmd/scan"]}]`, 1))
	f.write("tools/tests/test_fx.py", "VALUE = 1\n")
	f.write("tools/tests/test_user.py", "import test_fx\n\n\ndef test_user():\n    assert test_fx.VALUE\n")
	f.commit("a fixture and the test that imports it")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("rm", "-q", "tools/tests/test_fx.py")
	f.git("commit", "-q", "-m", "delete the fixture")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	for _, want := range []string{"pytest:test_user", "go:cmd/scan"} {
		if !strings.Contains(plan, want) {
			t.Errorf("deleting the fixture does not plan %s (the test that imported it, and the scanner that reads the directory): %q\n%s", want, plan, out)
		}
	}
	if strings.Contains(errs, "is not in") {
		t.Errorf("the deleted path is reported as not in the map:\n%s", errs)
	}
}

// A deleted file in discovery's scope that the base map has a row for selects at least the tests of that row, as it did before
// the rule: the row's other tests and the tests discovery gives the path at the base are joined, never replaced (#2881). The
// fixture's row lacks pytest:test_user, which only discovery at the base gives it.
func TestADeletedFileWithABaseRowSelectsAtLeastItsRowTests(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	toolsLine := `  {"name": "tools", "dir": "tools", "files": {"tools/y.py": ["pytest:test_y", "go:cmd/x"]}},` + "\n"
	f.writeMap(strings.Replace(testMap, toolsLine, toolsLine+`  {"name": "tools/tests", "dir": "tools/tests", "files": {"tools/tests/test_fx.py": ["go:cmd/x"], "tools/tests/test_gone.py": ["pytest:test_gone", "go:cmd/x", "pytest:test_extra"]}},`+"\n", 1))
	f.write("tools/tests/test_gone.py", "import test_fx\n\n\ndef test_gone():\n    pass\n")
	f.write("tools/tests/test_fx.py", "VALUE = 1\n")
	f.write("tools/tests/test_user.py", "import test_fx\n\n\ndef test_user():\n    assert test_fx.VALUE\n")
	f.commit("a test with a row, a fixture, and the test that imports the fixture")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("rm", "-q", "tools/tests/test_gone.py", "tools/tests/test_fx.py")
	f.git("commit", "-q", "-m", "delete the test and the fixture")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	if strings.Contains(out, "looked up in the map at the merge-base") {
		t.Errorf("a row the current map holds is labelled as looked up at the merge-base:\n%s", out)
	}
	for _, want := range []string{"go:cmd/x", "pytest:test_extra", "pytest:test_user"} {
		if !strings.Contains(plan, want) {
			t.Errorf("the plan %q lacks %s: a deleted file selected it before the rule (a row test, or the test that imported the fixture)\n%s", plan, want, out)
		}
	}
}

// A root documentation file that the committed map has a row for keeps that row's tests as well: a test that reads the file's
// text must still run while the row exists (#2881, review finding R1). Red first: the document case came before the row case.
func TestARootDocumentWithARowKeepsTheTestsOfItsRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.writeMap(strings.Replace(testMap, `"none": {"docs/a.md": "no test reads it", "docs/notes.txt": "no test reads it"}`, `"files": {"docs/a.md": ["pytest:test_reads_a_doc"]}, "none": {"docs/notes.txt": "no test reads it"}`, 1))
	f.commit("the map gives docs/a.md a test that reads it")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("docs/a.md", "a2\n")
	f.commit("change the document")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	for _, want := range []string{"pytest:test_reads_a_doc", "doc-paths", "go:cmd/one-home"} {
		if !strings.Contains(out, want) {
			t.Errorf("the plan lacks %s:\n%s", want, out)
		}
	}
}

// A root documentation file also selects the tests that name it: a test that quotes docs/a.md reads it, so the change must run that
// test, with or without a row (#2881). Red first: the documentation rule replaced what the references gave the document.
func TestARootDocumentAlsoSelectsTheTestsThatNameIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("tools/tests/test_reads_a.py", "DOC = \"docs/a.md\"\n\n\ndef test_reads_a():\n    pass\n")
	f.commit("a test that names docs/a.md")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("docs/a.md", "a2\n")
	f.commit("change the document")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	for _, want := range []string{"pytest:test_reads_a", "doc-paths"} {
		if !strings.Contains(out, want) {
			t.Errorf("the plan lacks %s:\n%s", want, out)
		}
	}
}

// A root documentation file runs the documentation checks and also the scanners and the walks that read it: a change to an ADR
// must still run the test that walks docs/adr (#2881, review finding). Red first: the plan held the documentation checks only.
func TestARootDocumentAlsoRunsTheScannersAndWalksThatReadIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.writeMap(strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "walk-test_docs_map", "globs": ["docs/**"], "tests": ["pytest:test_docs_map"]}, {"name": "elsewhere", "globs": ["src/**"], "tests": ["pytest:test_elsewhere"]}]`, 1))
	f.write("tools/tests/test_walks_docs.py", "from pathlib import Path\n\nROOT = Path(__file__).resolve().parents[2]\n\n\ndef test_walks_docs():\n    for p in (ROOT / \"docs\").rglob(\"*.md\"):\n        pass\n")
	f.commit("the map has a scanner on docs, and a test walks docs")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("docs/a.md", "a2\n")
	f.commit("change a root document")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	for _, want := range []string{"doc-paths", "go:cmd/one-home", "pytest:test_docs_map", "pytest:test_walks_docs"} {
		if !strings.Contains(plan, want) {
			t.Errorf("the plan %q lacks %s:\n%s", plan, want, out)
		}
	}
	if strings.Contains(plan, "pytest:test_elsewhere") || strings.Contains(plan, "gtest") {
		t.Errorf("the plan %q holds a test no scanner of docs/a.md names:\n%s", plan, out)
	}
}

// A new file of a kind that has no test of its own (a GitHub workflow) is covered with no row and no tests: the output says why, and
// the run does not stop. A file of a kind a build tree can give tests (a third-party source) still needs its row (#2881). Red first:
// both were "not in the map".
func TestANewFileOfAKindWithNoTestIsCoveredWithNoRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.writeMap(strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "gh-scan", "globs": [".github/**"], "tests": ["go:cmd/gh"]}]`, 1))
	f.commit("the map has a scanner on .github")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write(".github/workflows/new.yml", "name: new\n")
	f.commit("add a workflow with no map row")
	code, out, errs := f.run("-n")
	if code != 0 || !strings.Contains(out, ".github/workflows/new.yml -> (tree) : no tests of its own: GitHub configuration: no test reads this file") {
		t.Errorf("exit %d, want the workflow covered with the reason of its kind\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	if !strings.Contains(plan, "go:cmd/gh") {
		t.Errorf("the plan %q lacks the scanner that reads the workflow:\n%s", plan, out)
	}
	f.write("third_party/lib/new.c", "int x;\n")
	f.commit("add a third-party source with no row")
	if code, _, errs := f.run("-n"); code != exitUncovered || !strings.Contains(errs, "third_party/lib/new.c is not in") {
		t.Errorf("exit %d, want %d naming third_party/lib/new.c\n%s", code, exitUncovered, errs)
	}
}

// A deleted file of such a kind, with no row at the merge-base, is covered with no tests as well, not "not in the map" (#2881).
func TestADeletedFileOfAKindWithNoTestIsCoveredWithNoRow(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(".github/workflows/old.yml", "name: old\n")
	f.commit("a workflow")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.git("rm", "-q", ".github/workflows/old.yml")
	f.git("commit", "-q", "-m", "delete the workflow")
	code, out, errs := f.run("-n")
	if code != 0 || !strings.Contains(out, ".github/workflows/old.yml -> (tree) : no tests of its own") {
		t.Errorf("exit %d, want the deleted workflow covered with no tests\n%s\n%s", code, out, errs)
	}
}

// A pytest test that walks src/ is selected for a changed source file it never names, with no map edit: the walk is read from the
// tree's own text, as the generator reads it into map.json (#2881, the walks cut). Red first: the committed map has no scanner for
// the new test, so the plan holds the map's tests for the file and not the walking test.
func TestANewTestThatWalksTheTreeIsSelectedForAFileItWalks(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("tools/tests/test_walks_src.py", "from pathlib import Path\n\nROOT = Path(__file__).resolve().parents[2]\n\n\ndef test_walks_src():\n    for p in (ROOT / \"src\").rglob(\"*.cpp\"):\n        pass\n")
	f.commit("add a pytest test that walks src")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("src/a/x.cpp", "int x2;\n")
	f.write("docs/notes.txt", "n\n")
	f.commit("change a source the test walks, and a document it does not")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	if !strings.Contains(plan, "pytest:test_walks_src") {
		t.Errorf("the planned tests %q do not hold the test that walks src/:\n%s", plan, out)
	}
	if !strings.Contains(out, "src/a/x.cpp -> src/a :") || !strings.Contains(out, "discovered walks walk-test_walks_src: pytest:test_walks_src") {
		t.Errorf("the output does not say the walk selected the test for src/a/x.cpp:\n%s", out)
	}
	if strings.Contains(out, "docs/notes.txt -> docs : no tests of its own: no test reads it ; discovered walks") {
		t.Errorf("a document the walk does not reach was given the walking test:\n%s", out)
	}
}

// The walks of the tree add only what the plan lacks: a walk the committed map already carries is not said twice, and a root
// document that a test walks is given the test.
func TestDiscoveredWalksAddOnlyWhatTheMapLacks(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	m := strings.Replace(testMap, `"scanners": []`, `"scanners": [{"name": "walk-test_walks_both", "globs": ["src/**/*.cpp"], "tests": ["pytest:test_walks_both"]}]`, 1)
	f.writeMap(m)
	f.write("tools/tests/test_walks_both.py", "from pathlib import Path\n\nROOT = Path(__file__).resolve().parents[2]\n\n\ndef test_walks_both():\n    for p in (ROOT / \"src\").rglob(\"*.cpp\"):\n        pass\n    for p in (ROOT / \"docs\").rglob(\"*.md\"):\n        pass\n")
	f.commit("the map carries the walk of src; the test also walks docs")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("src/a/x.cpp", "int x2;\n")
	f.write("docs/a.md", "a2\n")
	f.commit("change a source and a root document")
	code, out, errs := f.run("-n")
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	if strings.Contains(out, "src/a/x.cpp -> src/a : build seams gtest:test_a gtest:test_b ; scanners walk-test_walks_both: pytest:test_walks_both ; discovered walks") {
		t.Errorf("a walk the map already carries was said to be discovered:\n%s", out)
	}
	if !strings.Contains(out, "src/a/x.cpp -> src/a : build seams gtest:test_a gtest:test_b ; scanners walk-test_walks_both") {
		t.Errorf("the map's own scanner is missing from the line for src/a/x.cpp:\n%s", out)
	}
	if !strings.Contains(out, "docs/a.md -> docs : a root documentation file") || !strings.Contains(out, "discovered walks walk-test_walks_both: pytest:test_walks_both") {
		t.Errorf("a root document that the test walks was not given it:\n%s", out)
	}
	var plan string
	for _, line := range strings.Split(out, "\n") {
		if strings.Contains(line, "test(s), in this order:") {
			plan = line
		}
	}
	if strings.Count(plan, "pytest:test_walks_both") != 1 {
		t.Errorf("the planned tests %q do not hold pytest:test_walks_both once:\n%s", plan, out)
	}
}

// tryGit runs git in the fixture and returns its output and error, for a command that is expected to fail (a cherry-pick that conflicts).
func (f *fixture) tryGit(args ...string) (string, error) {
	f.t.Helper()
	cmd := exec.Command("git", args...)
	cmd.Dir, cmd.Env = f.dir, f.env
	out, err := cmd.CombinedOutput()
	return string(out), err
}

// foldOrder is the order two branches are cherry-picked in.
type foldOrder struct{ first, second string }

// pytestFile is a pytest test file that defines one test, as a branch adds it.
func pytestFile(name string) string { return "def " + name + "():\n    pass\n" }

// Acceptance 7 of #2881: two branches that each add a test in one component fold onto the release line in either order with no
// conflict. The proof is a contrast on the same two branches: when each branch adds its test file and its row in the component's
// map file (the workflow before discovery), the second cherry-pick of either order conflicts on the component file; when each
// adds only its test file, both orders fold clean and the plan on the folded tip names both tests.
func TestTwoBranchesThatEachAddATestInOneComponentFoldInEitherOrderWithNoConflict(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	const (
		toolsLine = `  {"name": "tools", "dir": "tools", "files": {"tools/y.py": ["pytest:test_y", "go:cmd/x"]}},` + "\n"
		oneRow    = `{"tools/tests/test_a.py": ["pytest:test_a"]}`
		threeRows = `{"tools/tests/test_a.py": ["pytest:test_a"], "tools/tests/test_b.py": ["pytest:test_b"], "tools/tests/test_c.py": ["pytest:test_c"]}`
	)
	component := func(files string) string {
		return strings.Replace(testMap, toolsLine, toolsLine+`  {"name": "tools/tests", "dir": "tools/tests", "files": `+files+`},`+"\n", 1)
	}
	f.writeMap(component(oneRow))
	f.write("tools/tests/test_a.py", pytestFile("test_a"))
	f.commit("the release line: one test in tools/tests")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	base := "refs/remotes/origin/main"
	// A branch adds one test file, and, in the old workflow, its row: the component file holds the base row and the branch's own.
	branch := func(name string, withRow bool) {
		f.git("checkout", "-q", "-b", name, base)
		f.write("tools/tests/"+name+".py", pytestFile(name))
		if withRow {
			rows := strings.Replace(threeRows, `, "tools/tests/test_c.py": ["pytest:test_c"]`, "", 1)
			if name == "test_c" {
				rows = strings.Replace(threeRows, `, "tools/tests/test_b.py": ["pytest:test_b"]`, "", 1)
			}
			f.writeMap(component(rows))
		}
		f.commit("add " + name)
	}
	fold := func(into string, first, second string) (string, error) {
		f.git("checkout", "-q", "-b", into, base)
		if out, err := f.tryGit("cherry-pick", first); err != nil {
			f.t.Fatalf("%s: the first cherry-pick of %s failed: %v\n%s", into, first, err, out)
		}
		return f.tryGit("cherry-pick", second)
	}
	// The old workflow: each branch edits the component file the same way, at the same place.
	branch("test_b", true)
	branch("test_c", true)
	for _, order := range []foldOrder{{"test_b", "test_c"}, {"test_c", "test_b"}} {
		into := "rows_" + order.first + "_then_" + order.second
		out, err := fold(into, order.first, order.second)
		if err == nil {
			t.Errorf("with rows, %s then %s folded with no conflict; the contrast proves nothing:\n%s", order.first, order.second, out)
			continue
		}
		t.Logf("with rows, %s then %s: conflict, as before discovery: %s", order.first, order.second, strings.Split(out, "\n")[1])
		f.git("cherry-pick", "--abort")
	}
	// Discovery: each branch adds only its test file.
	f.git("branch", "-q", "-D", "test_b", "test_c")
	branch("test_b", false)
	branch("test_c", false)
	for _, order := range []foldOrder{{"test_b", "test_c"}, {"test_c", "test_b"}} {
		into := "norows_" + order.first + "_then_" + order.second
		if out, err := fold(into, order.first, order.second); err != nil {
			t.Fatalf("with no rows, %s then %s conflicted: %v\n%s", order.first, order.second, err, out)
		}
		code, out, errs := f.run("-n")
		if code != 0 {
			t.Fatalf("%s: exit %d\n%s\n%s", into, code, out, errs)
		}
		var plan string
		for _, line := range strings.Split(out, "\n") {
			if strings.Contains(line, "test(s), in this order:") {
				plan = line
			}
		}
		if !strings.Contains(plan, "pytest:test_b") || !strings.Contains(plan, "pytest:test_c") {
			t.Errorf("%s: the plan %q does not name both added tests:\n%s", into, plan, out)
		}
		t.Logf("with no rows, %s then %s: folded clean, plan: %s", order.first, order.second, strings.TrimPrefix(plan, "test-changed: "))
	}
}

// A root documentation file selects the documentation checks (#2881): docs/a.md has a no-test row, and the run is the
// documentation checks discovery gives it, not nothing and not the map's other tests. Red first: the map's row alone gives it no
// test, so the run plans nothing.
func TestARootDocumentSelectsTheDocumentationChecks(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("docs/a.md", "a2\n")
	f.commit("docs")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	calls := strings.Join(f.calls(), "\n")
	if !strings.Contains(calls, "tools/verify_doc_paths.py") || !strings.Contains(calls, "./cmd/one-home") {
		t.Errorf("calls do not run the documentation checks:\n%s", calls)
	}
	if strings.Contains(calls, "gtest") || strings.Contains(calls, "./cmd/x") {
		t.Errorf("a root document ran tests other than the documentation checks:\n%s", calls)
	}
	if !strings.Contains(out, "a root documentation file: the documentation checks") {
		t.Errorf("output does not say the path selects the documentation checks:\n%s", out)
	}
}

// A change to a pytest test the map has a row for runs the map's tests and also the tests discovery gives that path: another
// committed test names it, so its id joins the run (#2881, the union for a mapped path in discovery's scope). Red under a mutant
// that drops discovery's ids for a mapped path.
func TestAMappedPathAlsoRunsWhatDiscoveryAddsForIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	mapped := strings.Replace(testMap, `{"name": "docs", "dir": "docs",`,
		`{"name": "tools/tests", "dir": "tools/tests", "files": {"tools/tests/test_names_y.py": ["pytest:test_names_y"]}},`+"\n"+
			`  {"name": "docs", "dir": "docs",`, 1)
	f.writeMap(mapped)
	f.write("tools/tests/test_names_y.py", "Y = \"tools/y.py\"\n\ndef test_names_y():\n    pass\n")
	f.write("tools/tests/test_other_y.py", "OTHER = \"tools/tests/test_names_y.py\"\n\ndef test_other_y():\n    pass\n")
	f.commit("the map row, and a test that names the mapped test, in the base")
	f.git("update-ref", "refs/remotes/origin/main", "HEAD")
	f.write("tools/tests/test_names_y.py", "Y = \"tools/y.py\"\n\ndef test_names_y():\n    assert True\n")
	f.commit("a change to the mapped test only")
	code, out, errs := f.run()
	if code != 0 {
		t.Fatalf("exit %d\n%s\n%s", code, out, errs)
	}
	calls := strings.Join(f.calls(), "\n")
	for _, want := range []string{"test_names_y", "test_other_y"} {
		if !strings.Contains(calls, want) {
			t.Errorf("the run does not include %s:\n%s", want, calls)
		}
	}
}

func TestPytestFilesOfOneCallGetTheirOwnJUnitResult(t *testing.T) {
	t.Parallel()
	data := []byte(`<testsuites><testsuite name="pytest"><testcase classname="tools.tests.test_a" name="test_one" time="0.5"/><testcase classname="tools.tests.test_b.TestCls" name="test_two" time="0.25"><failure message="boom"/></testcase></testsuite></testsuites>`)
	got, err := junitResults(data, []string{"test_a", "test_b", "test_c"})
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]junitResult{
		"test_a": {tests: 1, seconds: 0.5},
		"test_b": {tests: 1, failed: true, seconds: 0.25},
	}
	if !reflect.DeepEqual(got, want) {
		t.Errorf("results = %+v, want %+v", got, want)
	}
}

// A gtest id runs as `just test-auth-unit <binary>`, which loads Wine and refuses every run (justfile _wine-shelved). A land
// skips it as shelved, says so, and does not fail, whether or not tools/test_shelf.json names it: the fixture's shelf is
// empty, and the fake just is never called for the gtest ids.
func TestAWineBoundGTestTheShelfDoesNotNameIsSkippedAndSaid(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/a/x.cpp", "changed\n")
	var out, errb bytes.Buffer
	code := run(context.Background(), []string{"-repo", f.dir}, f.env, &out, &errb)
	if code != 0 {
		t.Fatalf("exit %d, stderr %q, stdout %q", code, errb.String(), out.String())
	}
	for _, id := range []string{"gtest:test_a", "gtest:test_b"} {
		want := "SHELVED " + id + ": not run: loads Wine, and the recipe it runs through (justfile _wine-shelved) refuses every run; it runs only as a system test or natively, -heavy does not run it\n"
		if !strings.Contains(out.String(), want) {
			t.Errorf("output lacks %q:\n%s", want, out.String())
		}
		if strings.Contains(out.String(), "SHELVED "+id+": not run: loads Wine, and the recipe it runs through (justfile _wine-shelved) refuses every run (shelved") {
			t.Errorf("the line names a shelf entry that does not exist:\n%s", out.String())
		}
	}
	for _, c := range f.calls() {
		if strings.Contains(c, "test-auth-unit") {
			t.Errorf("a Wine-bound call was made: %q", c)
		}
	}
}
