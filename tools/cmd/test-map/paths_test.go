package main

import (
	"bytes"
	"context"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
)

// The -paths checks: the tests build a map with the fixture's trees present, then change the tree or the map and check
// the named paths against it. Each test names the case it kills in its failure message.

// The component file of src/runtime/tests and the root's, as the map names them.
const (
	testsComponentFile  = "components/src~runtime~tests.jsonl"
	rootComponentFile   = "components/(root).jsonl"
	noTestComponentFile = "components/third_party~lib.jsonl"
	testAPath           = "src/runtime/tests/test_a.cpp"
	cmakePath           = "CMakeLists.txt"
	noTestPath          = "third_party/lib/NOTICE.txt"
	absentTreeName      = "nowhere"
	reasonNoTest        = "a vendored third-party notice: no test reads it"
)

// gtestA is the fixture of one GTest, test_a, whose source test_a.cpp is an input of `all` (inputsAll) and of its own
// executable (inputsExe): the build target and gtest:test_a both name the file.
func (f *fixture) gtestA(inputsAll, inputsExe string) {
	f.t.Helper()
	f.write("src/runtime/CMakeLists.txt", "add_executable(test_a tests/test_a.cpp)\n")
	f.write(testAPath, "")
	f.write(noTestPath, "")
	f.track()
	f.ninjaOut(fakeTree, "targets all", "bin/test_a.exe: CXX\n")
	f.ninjaOut(fakeTree, "inputs bin/test_a.exe", inputsExe)
	f.ninjaOut(fakeTree, "inputs all", inputsAll)
}

// writeMap runs the full generator, which must succeed: the map is then the tracked map of the checks.
func (f *fixture) writeMap(t *testing.T) {
	t.Helper()
	if code, _, stderr := f.run(); code != 0 {
		t.Fatalf("write the map: exit %d: %s", code, stderr)
	}
}

// editOut replaces old by new in a file of the written map, failing when old is not there, so an edit that changes
// nothing cannot pass for a check.
func (f *fixture) editOut(t *testing.T, file, old, new string) {
	t.Helper()
	p := filepath.Join(f.out, filepath.FromSlash(file))
	data, err := os.ReadFile(p)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(data), old) {
		t.Fatalf("%s does not hold %q; the edit would change nothing", file, old)
	}
	if err := os.WriteFile(p, []byte(strings.Replace(string(data), old, new, 1)), fileMode); err != nil {
		t.Fatal(err)
	}
}

// runWith is the command over the fixture with the given trees directory and arguments.
func (f *fixture) runWith(trees string, args ...string) (int, string, string) {
	var out, errb bytes.Buffer
	all := append([]string{"-repo", f.repo, "-trees", trees, "-out", f.out}, args...)
	code := run(context.Background(), all, f.env, &out, &errb)
	return code, out.String(), errb.String()
}

// absent is a trees directory with no build tree in it.
func (f *fixture) absent() string { return filepath.Join(f.repo, absentTreeName) }

// A -paths list without -check is a usage error, named as one.
func TestPathsWithoutCheckIsExit2NamingIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	code, _, stderr := f.run("-paths", noTestPath)
	if code != exitCannotMake || !strings.Contains(stderr, "-paths is valid only with -check") {
		t.Fatalf("exit %d, want %d naming the -check rule; stderr %q", code, exitCannotMake, stderr)
	}
}

// A named path the checkout does not track is a usage error, naming the path.
func TestPathsOfAPathNotTrackedIsExit2NamingIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	code, _, stderr := f.run("-check", "-paths", "nope/none.txt")
	if code != exitCannotMake || !strings.Contains(stderr, "nope/none.txt is not a tracked file") {
		t.Fatalf("exit %d, want %d naming the path; stderr %q", code, exitCannotMake, stderr)
	}
}

// A -paths value that names no path is a usage error.
func TestPathsNamingNoPathIsExit2(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	code, _, stderr := f.run("-check", "-paths", " , ")
	if code != exitCannotMake || !strings.Contains(stderr, "-paths names no path") {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitCannotMake, stderr)
	}
}

// A path whose row is the one the generator writes passes, and the output says what it verified.
func TestPathsWithTheRightRowPassesAndSaysWhatItVerified(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.write(cmakePath, "")
	f.track()
	f.writeMap(t)
	code, stdout, stderr := f.run("-check", "-paths", noTestPath+","+cmakePath)
	if code != 0 {
		t.Fatalf("exit %d, want 0: stderr %q", code, stderr)
	}
	for _, want := range []string{
		"no test " + noTestPath + ": the generator gives none either",
		"verified " + cmakePath + ": build",
		"-check -paths: 2 path(s): 1 verified, 0 skipped (see above), 1 with no test",
	} {
		if !strings.Contains(stdout, want) {
			t.Errorf("stdout does not say %q: %q", want, stdout)
		}
	}
}

// The file-list form and the comma form name the same paths, so they give the same output and exit code. The list file
// has a blank line and padding, which neither form may turn into a path.
func TestPathsFileListAndCommaFormAgree(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.write(cmakePath, "")
	f.track()
	f.writeMap(t)
	list := filepath.Join(t.TempDir(), "paths.txt")
	if err := os.WriteFile(list, []byte(noTestPath+"\n\n  "+cmakePath+"  \n"), fileMode); err != nil {
		t.Fatal(err)
	}
	fileCode, fileOut, fileErr := f.run("-check", "-paths", "@"+list)
	commaCode, commaOut, commaErr := f.run("-check", "-paths", noTestPath+", "+cmakePath)
	if fileCode != 0 || commaCode != 0 {
		t.Fatalf("exit file=%d comma=%d, want 0; stderr %q %q", fileCode, commaCode, fileErr, commaErr)
	}
	if fileOut != commaOut {
		t.Errorf("the file-list form and the comma form differ:\nfile:  %q\ncomma: %q", fileOut, commaOut)
	}
}

// A row out of the generator's order fails with no build tree at all: the order is the tracked file's own.
func TestPathsRowOutOfOrderFailsWithNoTrees(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.gtestA(f.abs(testAPath)+"\n", f.abs(testAPath)+"\n")
	f.writeMap(t)
	f.editOut(t, testsComponentFile, `"tests":["build","gtest:test_a"]`, `"tests":["gtest:test_a","build"]`)
	code, _, stderr := f.runWith(f.absent(), "-check", "-paths", testAPath)
	if code != exitUncovered || !strings.Contains(stderr, testsComponentFile+" differs at line 2") {
		t.Fatalf("exit %d, want %d naming the component file's line; stderr %q", code, exitUncovered, stderr)
	}
	want := `expected row: {"file":"` + testAPath + `","tests":["build","gtest:test_a"]}`
	if !strings.Contains(stderr, want) {
		t.Errorf("the expected row is not the generator's order over the ids the row could hold: want %q in %q", want, stderr)
	}
}

// An id the present tree gives a path, which the tracked row lacks, fails naming the id.
func TestPathsMissingIDFromAPresentTreeFails(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.gtestA(f.abs(testAPath)+"\n", "")
	f.writeMap(t)
	f.ninjaOut(fakeTree, "inputs bin/test_a.exe", f.abs(testAPath)+"\n")
	code, _, stderr := f.run("-check", "-paths", testAPath)
	if code != exitUncovered || !strings.Contains(stderr, "gtest:test_a is missing from the tracked row") {
		t.Fatalf("exit %d, want %d naming gtest:test_a; stderr %q", code, exitUncovered, stderr)
	}
}

// An id the tracked row has that the present trees do not give fails, naming the id.
func TestPathsIDNoPresentTreeGivesFails(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.gtestA(f.abs(testAPath)+"\n", f.abs(testAPath)+"\n")
	f.writeMap(t)
	f.ninjaOut(fakeTree, "inputs all", "")
	code, _, stderr := f.run("-check", "-paths", testAPath)
	if code != exitUncovered || !strings.Contains(stderr, "build is not produced by the generator") {
		t.Fatalf("exit %d, want %d naming build; stderr %q", code, exitUncovered, stderr)
	}
}

// An id that only an absent tree gives is skipped and named, with the tree, and the absent tree is named once.
func TestPathsIDOnlyAnAbsentTreeGivesIsSkippedAndNamed(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.gtestA(f.abs(testAPath)+"\n", f.abs(testAPath)+"\n")
	f.writeMap(t)
	code, stdout, stderr := f.runWith(f.absent(), "-check", "-paths", testAPath)
	if code != 0 {
		t.Fatalf("exit %d, want 0 (the ids are not verifiable here, not wrong): stderr %q", code, stderr)
	}
	for _, want := range []string{
		"trees absent (ids only they give are not verified): ",
		fakeTree + " (just build)",
		"skipped " + testAPath + ": " + fakeTree + " absent, not verified: build, gtest:test_a",
		"-check -paths: 1 path(s): 0 verified, 1 skipped (see above), 0 with no test",
	} {
		if !strings.Contains(stdout, want) {
			t.Errorf("stdout does not say %q: %q", want, stdout)
		}
	}
	if strings.Contains(stdout, "verified "+testAPath) {
		t.Errorf("stdout says the skipped path verified something: %q", stdout)
	}
}

// A path verified from the repository alone and a path whose ids need an absent tree are both reported.
func TestPathsVerifiedAndSkippedInOneRun(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(cmakePath, "")
	f.gtestA(f.abs(testAPath)+"\n", f.abs(testAPath)+"\n")
	f.writeMap(t)
	code, stdout, stderr := f.runWith(f.absent(), "-check", "-paths", cmakePath+","+testAPath)
	if code != 0 {
		t.Fatalf("exit %d, want 0: stderr %q", code, stderr)
	}
	for _, want := range []string{"verified " + cmakePath + ": build", "skipped " + testAPath + ": " + fakeTree + " absent"} {
		if !strings.Contains(stdout, want) {
			t.Errorf("stdout does not say %q: %q", want, stdout)
		}
	}
}

// A file the map has no row for fails: a tracked file added after the map was written.
func TestPathsFileWithNoRowIsExit1NamingIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	f.write("third_party/lib/new.txt", "")
	f.track()
	code, _, stderr := f.run("-check", "-paths", "third_party/lib/new.txt")
	if code != exitUncovered || !strings.Contains(stderr, "third_party/lib/new.txt: the map has no row for it") {
		t.Fatalf("exit %d, want %d naming the file; stderr %q", code, exitUncovered, stderr)
	}
}

// A no-test reason that differs from the rule's reason fails.
func TestPathsReasonDifferingFromTheRuleFails(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	f.editOut(t, noTestComponentFile, reasonNoTest, "wrong reason")
	code, _, stderr := f.run("-check", "-paths", noTestPath)
	if code != exitUncovered || !strings.Contains(stderr, "reason differs from the rule") {
		t.Fatalf("exit %d, want %d naming the reason; stderr %q", code, exitUncovered, stderr)
	}
}

// A row that says a file has no test while the generator gives it tests fails.
func TestPathsNoneRowButTheGeneratorGivesTestsFails(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(cmakePath, "")
	f.track()
	f.writeMap(t)
	f.editOut(t, rootComponentFile, `"file":"CMakeLists.txt","tests":["build"]`, `"file":"CMakeLists.txt","none":"wrong"`)
	code, _, stderr := f.run("-check", "-paths", cmakePath)
	if code != exitUncovered || !strings.Contains(stderr, "the map says it has no test") {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitUncovered, stderr)
	}
}

// A map that is not there is exit 1, as the full -check says, and names the recipe that writes it.
func TestPathsWithNoMapIsExit1(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	if err := os.Remove(filepath.Join(f.out, testmap.HeaderFile)); err != nil {
		t.Fatal(err)
	}
	code, _, stderr := f.run("-check", "-paths", noTestPath)
	if code != exitUncovered || !strings.Contains(stderr, "run just test-map") {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitUncovered, stderr)
	}
}

// A file of the map directory is not checked by -paths: the full -check covers it, and the mode says so.
func TestPathsOfAMapFileIsNotCheckedHere(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.write("tools/test_map/map.json", "{}\n")
	f.track()
	f.writeMap(t)
	code, stdout, stderr := f.run("-check", "-paths", "tools/test_map/map.json")
	if code != 0 || !strings.Contains(stdout, "tools/test_map/map.json: a file of the map directory, checked by the full -check") {
		t.Fatalf("exit %d, want 0 saying so; stdout %q stderr %q", code, stdout, stderr)
	}
	if !strings.Contains(stdout, "-check -paths: 1 path(s): 0 verified, 1 skipped (see above), 0 with no test") {
		t.Errorf("a map file is not counted as skipped in the closing line: %q", stdout)
	}
}

// An id only an absent whole tree gives (the scripting tree's "all") is skipped and named with that tree.
func TestPathsIDOfAnAbsentWholeTreeIsSkipped(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/fx/x.cpp", "")
	f.track()
	f.ninjaOut("scripting-mingw-shared", "inputs all", f.abs("src/fx/x.cpp")+"\n")
	f.writeMap(t)
	code, stdout, stderr := f.runWith(f.absent(), "-check", "-paths", "src/fx/x.cpp")
	if code != 0 || !strings.Contains(stdout, "scripting-mingw-shared, scripting-mingw-pervm, script-check absent, not verified: just:test-scripting") {
		t.Fatalf("exit %d, want 0 naming the scripting trees as skipped; stdout %q stderr %q", code, stdout, stderr)
	}
}

// An id only an absent Quest preset gives (its tree is configured from the preset) is skipped and named with the tree.
func TestPathsIDOfAnAbsentQuestPresetIsSkipped(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write("src/quest/x.cpp", "")
	f.track()
	f.ninjaOut("quest-host-shared", "inputs host-tests-shared", f.abs("src/quest/x.cpp")+"\n")
	f.writeMap(t)
	code, stdout, stderr := f.runWith(f.absent(), "-check", "-paths", "src/quest/x.cpp")
	if code != 0 || !strings.Contains(stdout, "skipped src/quest/x.cpp: quest-host-shared absent, not verified: just:test-quest-shared") {
		t.Fatalf("exit %d, want 0 naming the Quest tree as skipped; stdout %q stderr %q", code, stdout, stderr)
	}
}

// A file in a directory that has no component at all is a difference: the map has no row for it, in any component.
func TestPathsFileInADirectoryWithNoComponentIsExit1NamingIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	f.write("newdir/y.txt", "")
	f.track()
	code, _, stderr := f.run("-check", "-paths", "newdir/y.txt")
	if code != exitUncovered || !strings.Contains(stderr, "newdir/y.txt: the map has no row for it") {
		t.Fatalf("exit %d, want %d naming the file; stderr %q", code, exitUncovered, stderr)
	}
}

// A -paths value of blanks only, given as an explicit empty value, is a usage error, not the full check.
func TestPathsEmptyValueIsExit2NamingIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	code, _, stderr := f.run("-check", "-paths", "")
	if code != exitCannotMake || !strings.Contains(stderr, "-paths names no path") {
		t.Fatalf("exit %d, want %d naming the empty list; stderr %q", code, exitCannotMake, stderr)
	}
}

// A path repeated in the list, with blanks and padding around it, is checked once.
func TestPathsRepeatedPathsAreDroppedOnce(t *testing.T) {
	t.Parallel()
	got, err := readPaths(" docs/x.md, docs/x.md,,docs/x.md ,  ,CMakeLists.txt,docs/x.md")
	if err != nil {
		t.Fatal(err)
	}
	want := []string{"docs/x.md", "CMakeLists.txt"}
	if strings.Join(got, "|") != strings.Join(want, "|") {
		t.Fatalf("readPaths = %q, want %q: a repeat is checked twice or a blank is a path", got, want)
	}
}

// A map that does not parse is a failure of the map (exit 1), named as not parsing, not a usage error.
func TestPathsUnparsableMapIsExit1(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	f.editOut(t, noTestComponentFile, `{"file"`, `{"file`)
	code, _, stderr := f.run("-check", "-paths", noTestPath)
	if code != exitUncovered || !strings.Contains(stderr, "does not parse") {
		t.Fatalf("exit %d, want %d naming the unparsable map; stderr %q", code, exitUncovered, stderr)
	}
}

// The expected row of a path with ids is every id the row could hold, verified, missing and skipped, in the generator's
// order (Map.Order): a missing build id, a skipped gtest: id and a verified go: id, in the order a run takes them.
func TestPathsExpectedRowIsPrintedInOrder(t *testing.T) {
	t.Parallel()
	chk := pathCheck{
		verified: []string{"go:cmd/a"},
		missing:  []string{"build"},
		skipped:  map[string][]string{"some-tree": {"gtest:x"}},
	}
	got := expectedRow(&testmap.Map{}, "src/a.cpp", chk)
	want := rowLine(rowRecord{File: "src/a.cpp", Tests: []string{"build", "gtest:x", "go:cmd/a"}})
	if got != want {
		t.Fatalf("expected row = %s, want %s (the generator's order)", got, want)
	}
}

// A file argument that cannot be read is a usage error that names the file, so the builder sees which list was wrong.
func TestPathsUnreadableFileNamesIt(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	missing := filepath.Join(t.TempDir(), "missing-list.txt")
	code, _, stderr := f.run("-check", "-paths", "@"+missing)
	if code != exitCannotMake || !strings.Contains(stderr, "missing-list.txt") {
		t.Fatalf("exit %d, want %d naming the file; stderr %q", code, exitCannotMake, stderr)
	}
}

// The closing line counts a path with a skipped id as skipped, not verified, and a path with no test as no test.
func TestPathsClosingLineCountsSkippedAndNoTest(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.track()
	f.writeMap(t)
	code, stdout, stderr := f.run("-check", "-paths", noTestPath)
	if code != 0 || !strings.Contains(stdout, "-check -paths: 1 path(s): 0 verified, 0 skipped (see above), 1 with no test") {
		t.Fatalf("exit %d, want 0 with the no-test count; stdout %q stderr %q", code, stdout, stderr)
	}
}

// A file in discovery's scope (a Go file under tools/, a pytest file, a root document) has no row and needs none: the
// check names it as found from the tree and counts it, and exits 0. The same new file outside the scope still fails
// (TestPathsFileWithNoRowIsExit1NamingIt), so the exemption is the scope and nothing wider.
func TestPathsAFileInDiscoveryScopeNeedsNoRow(t *testing.T) {
	t.Parallel()
	for _, p := range []string{"tools/internal/newpkg/new.go", "tools/tests/test_new.py", "docs/new.md"} {
		f := newFixture(t)
		f.write(noTestPath, "")
		f.track()
		f.writeMap(t)
		f.write(p, "")
		f.track()
		code, stdout, stderr := f.run("-check", "-paths", p)
		if code != 0 {
			t.Fatalf("%s: exit %d, want 0 (a file in discovery's scope has no row to check); stderr %q", p, code, stderr)
		}
		for _, want := range []string{p + ": in discovery's scope", "1 path(s): 0 verified, 0 skipped (see above), 0 with no test, 1 found from the tree (no row)"} {
			if !strings.Contains(stdout, want) {
				t.Fatalf("%s: stdout does not say %q: %q", p, want, stdout)
			}
		}
	}
}

// The generator writes no row for a file discovery covers (a Go file under tools/, a pytest file, a root document, a file a fixed
// rule names), and no component for a directory that holds only such files: the committed map holds what the tree cannot give
// (#2881, acceptance 5). A file outside the scope keeps its row, and so does its component.
func TestTheGeneratorWritesNoRowForAFileDiscoveryCovers(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	f.write(noTestPath, "")
	f.write("docs/adr/0001-x.md", "")
	f.write("tools/internal/z/z.go", "package z\n")
	f.write("tools/tests/test_z.py", "def test_z():\n    pass\n")
	f.write("tests/system/new_test.go", "")
	f.write(".github/workflows/x.yml", "")
	f.track()
	f.writeMap(t)
	files, err := testmap.ReadFiles(f.out)
	if err != nil {
		t.Fatal(err)
	}
	tm, err := testmap.ParseFiles(files)
	if err != nil {
		t.Fatal(err)
	}
	rows := map[string]bool{}
	for _, c := range tm.Components {
		for file := range c.Files {
			rows[file] = true
		}
		for file := range c.None {
			rows[file] = true
		}
	}
	for _, file := range []string{"docs/adr/0001-x.md", "tools/internal/z/z.go", "tools/tests/test_z.py", "tests/system/new_test.go", ".github/workflows/x.yml"} {
		if rows[file] {
			t.Errorf("the generator wrote a row for %s, which discovery covers", file)
		}
	}
	for _, dir := range []string{"docs/adr", "tools/internal/z", "tools/tests", "tests/system", ".github/workflows"} {
		for _, c := range tm.Components {
			if c.Dir == dir {
				t.Errorf("the generator wrote the component %s, which holds only files discovery covers", dir)
			}
		}
	}
	if !rows[noTestPath] {
		t.Errorf("the generator dropped the row of %s, which is outside discovery's scope", noTestPath)
	}
}
