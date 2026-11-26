package treetests

import (
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"testing"
)

// newRepo makes a git repository under a temporary directory holding the given files (slash-separated paths), all of them
// tracked, so the discovery reads them as the map does: the tracked files of the repository.
func newRepo(t *testing.T, files map[string]string) string {
	t.Helper()
	root := t.TempDir()
	for name, text := range files {
		p := filepath.Join(root, filepath.FromSlash(name))
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	for _, args := range [][]string{{"init", "-q"}, {"add", "-A"}} {
		if out, err := exec.Command("git", append([]string{"-C", root}, args...)...).CombinedOutput(); err != nil {
			t.Fatalf("git %v: %v: %s", args, err, out)
		}
	}
	return root
}

// A new test file in an existing Go package is found from the tree: the package's files and its test id are read from the
// directory, with no index file written.
func TestDiscoverFindsANewGoTestFileWithNoIndexEdit(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/internal/fixture/fixture.go":      "package fixture\n",
		"tools/internal/fixture/fixture_test.go": "package fixture\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, file := range []string{"tools/internal/fixture/fixture.go", "tools/internal/fixture/fixture_test.go"} {
		if !slices.Contains(cov[file], "go:internal/fixture") {
			t.Errorf("%s is covered by %v, want go:internal/fixture", file, cov[file])
		}
	}
}

// A new pytest file under tools/tests is found from the tree: its id is pytest:<its stem>, and the file covers itself.
func TestDiscoverFindsANewPytestFileWithNoIndexEdit(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_fixture.py": "def test_fixture():\n    pass\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/tests/test_fixture.py"]; !slices.Contains(got, "pytest:test_fixture") {
		t.Errorf("tools/tests/test_fixture.py is covered by %v, want pytest:test_fixture", got)
	}
}

// A source the directory's CMakeLists globs is covered by the build, with no edit to any index: a file added later is
// found, and a file the directory's REMOVE_ITEM line excludes is not.
func TestDiscoverFindsAGlobbedRuntimeSourceWithNoEdit(t *testing.T) {
	t.Parallel()
	cmake := "file(GLOB NEVR_RUNTIME_FIXTURE_SOURCES CONFIGURE_DEPENDS \"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp\")\n" +
		"list(REMOVE_ITEM NEVR_RUNTIME_FIXTURE_SOURCES \"${CMAKE_CURRENT_SOURCE_DIR}/dropped.cpp\")\n" +
		"target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_FIXTURE_SOURCES})\n"
	root := newRepo(t, map[string]string{
		"tools/README.md":                    "fixture\n",
		"src/runtime/fixture/CMakeLists.txt": cmake,
		"src/runtime/fixture/kept.cpp":       "",
		"src/runtime/fixture/dropped.cpp":    "",
		// added after the CMake was written, with no edit to it
		"src/runtime/fixture/added.cpp": "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, file := range []string{"src/runtime/fixture/kept.cpp", "src/runtime/fixture/added.cpp"} {
		if !slices.Contains(cov[file], "build") {
			t.Errorf("%s is covered by %v, want build", file, cov[file])
		}
	}
	if got := cov["src/runtime/fixture/dropped.cpp"]; slices.Contains(got, "build") {
		t.Errorf("dropped.cpp is excluded by REMOVE_ITEM but is covered by %v", got)
	}
}

// A pytest test that names a tracked file by its repository path covers that file (the references rule): here a C++
// source, which no build rule of this tree covers in the fixture. Red first: the discovery reads no references yet.
func TestDiscoverFindsAFileAPytestTestNames(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_names.py": "PATH = \"src/foo/bar.cpp\"\n\ndef test_names():\n    pass\n",
		"src/foo/bar.cpp":           "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["src/foo/bar.cpp"]; !slices.Contains(got, "pytest:test_names") {
		t.Errorf("src/foo/bar.cpp is covered by %v, want pytest:test_names", got)
	}
}

// A pytest test that names a tracked file by its basename, quoted, covers it when the basename is unique in the tree and at
// least minUniqueBasename long (the references rule). Red first: only full paths are read yet.
func TestDiscoverFindsAFileAPytestTestNamesByItsUniqueBasename(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_names.py": "NAME = \"bar.cpp\"\n\ndef test_names():\n    pass\n",
		"src/foo/bar.cpp":           "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["src/foo/bar.cpp"]; !slices.Contains(got, "pytest:test_names") {
		t.Errorf("src/foo/bar.cpp is covered by %v, want pytest:test_names (its basename is quoted in the test)", got)
	}
}

// A pytest test that names a tracked directory in quotes covers every tracked file under it (the references rule). Red
// first: the discovery reads no directory references yet.
func TestDiscoverFindsTheFilesUnderADirectoryAPytestTestQuotes(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_dirs.py": "ROOT = \"src/foo\"\n\ndef test_dirs():\n    pass\n",
		"src/foo/bar.cpp":          "",
		"src/foo/deep/baz.h":       "",
		"src/other/qux.cpp":        "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, file := range []string{"src/foo/bar.cpp", "src/foo/deep/baz.h"} {
		if !slices.Contains(cov[file], "pytest:test_dirs") {
			t.Errorf("%s is covered by %v, want pytest:test_dirs (its directory is quoted in the test)", file, cov[file])
		}
	}
	if got := cov["src/other/qux.cpp"]; slices.Contains(got, "pytest:test_dirs") {
		t.Errorf("src/other/qux.cpp is not under a quoted directory but is covered by %v", got)
	}
}

// A root documentation file is covered by the documentation checks and by the tests that name it (#2881): a pytest test that
// names AGENTS.md reads it, so a change to it must run that test. Red first: the documentation rule replaced what the references
// gave AGENTS.md.
func TestDiscoverGivesARootDocumentTheDocumentationChecksAndTheTestsThatNameIt(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_names.py": "DOC = \"AGENTS.md\"\n\ndef test_names():\n    pass\n",
		"AGENTS.md":                 "# fixture\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	got := cov["AGENTS.md"]
	if !slices.Contains(got, "pytest:test_names") {
		t.Errorf("AGENTS.md is covered by %v, want pytest:test_names, which names it", got)
	}
	if !slices.Contains(got, "doc-paths") {
		t.Errorf("AGENTS.md is covered by %v, want the documentation checks (doc-paths among them)", got)
	}
}

// A pytest test that spells a tracked path as quoted parts joined by slashes or commas covers that file, and the parts
// may begin with a part that is not the path's own (the references rule, the chained parts of the current map). Red first:
// the discovery reads no chained parts yet. tools/x.py is short enough that its basename alone names nothing. A docs/ file is
// not used here: a root documentation file is also covered by the tests that name it (docs.go).
func TestDiscoverFindsAFileAPytestTestSpellsAsQuotedParts(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_chain.py": "PATH = os.path.join(\"scripts\", \"tools\", \"x.py\")\n\ndef test_chain():\n    pass\n",
		"tools/x.py":                "# fixture\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/x.py"]; !slices.Contains(got, "pytest:test_chain") {
		t.Errorf("tools/x.py is covered by %v, want pytest:test_chain (the path is spelled as quoted parts)", got)
	}
}

// A pytest test that spells a tracked directory as quoted parts covers every tracked file under it, and no other (the
// chained-part rule, the directory case). Red first: the discovery reads no chained parts yet.
func TestDiscoverFindsTheFilesUnderADirectoryAPytestTestSpellsAsQuotedParts(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_chain.py": "DIR = os.path.join(\"src\", \"shared\")\n\ndef test_chain():\n    pass\n",
		"src/shared/planning.cpp":   "",
		"src/shared/n_rules.cpp":    "",
		"src/other/x.cpp":           "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, file := range []string{"src/shared/planning.cpp", "src/shared/n_rules.cpp"} {
		if got := cov[file]; !slices.Contains(got, "pytest:test_chain") {
			t.Errorf("%s is covered by %v, want pytest:test_chain (its directory is spelled as quoted parts)", file, got)
		}
	}
	if got := cov["src/other/x.cpp"]; slices.Contains(got, "pytest:test_chain") {
		t.Errorf("src/other/x.cpp is covered by %v: the test names src and shared, not src/other", got)
	}
}

// A pytest test that imports a tools module covers that module when its stem is unique in the tree (the references rule, the
// module-import clause of the current map). Red first: the discovery reads no module imports yet.
func TestDiscoverFindsAToolsModuleAPytestTestImports(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_module.py": "import fixturehelper\n\ndef test_module():\n    fixturehelper.helper()\n",
		"tools/fixturehelper.py":     "def helper():\n    pass\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/fixturehelper.py"]; !slices.Contains(got, "pytest:test_module") {
		t.Errorf("tools/fixturehelper.py is covered by %v, want pytest:test_module (the test imports it)", got)
	}
}

// A test_*.py file that defines no test is a fixture: it has no id of its own, and a test that imports it covers it and what
// it names (the fixture rule of the current map). Red first: every test_*.py file is read as a test yet.
func TestDiscoverGivesAFixtureNoIdAndCoversItThroughTheTestThatImportsIt(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_helpers.py": "PATH = \"tools/fixturehelper.py\"\n",
		"tools/tests/test_uses.py":    "from test_helpers import PATH\n\ndef test_uses():\n    assert PATH\n",
		"tools/fixturehelper.py":      "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/tests/test_helpers.py"]; slices.Contains(got, "pytest:test_helpers") {
		t.Errorf("the fixture is covered by %v: a fixture has no id of its own", got)
	}
	if got := cov["tools/tests/test_helpers.py"]; !slices.Contains(got, "pytest:test_uses") {
		t.Errorf("the fixture is covered by %v, want pytest:test_uses (the test imports it)", got)
	}
	if got := cov["tools/fixturehelper.py"]; !slices.Contains(got, "pytest:test_uses") {
		t.Errorf("tools/fixturehelper.py is covered by %v, want pytest:test_uses (the fixture names it)", got)
	}
}

// A tools module whose stem is not unique in the tree is no target: an import of that stem names no file (the module rule of the
// current map). Red under a mutant that drops the uniqueness check.
func TestDiscoverDoesNotCoverAToolsModuleWhoseStemIsNotUnique(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_dupe.py":     "import fixturehelper\n\ndef test_dupe():\n    fixturehelper.helper()\n",
		"tools/fixturehelper.py":       "def helper():\n    pass\n",
		"tools/other/fixturehelper.py": "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/fixturehelper.py"]; slices.Contains(got, "pytest:test_dupe") {
		t.Errorf("tools/fixturehelper.py is covered by %v: its stem is not unique, so the import names no file", got)
	}
}

// A file of a Go package is covered by each package that depends on it, transitively (the dependency rule of the current map,
// which reads go list's Deps). Red first: a package's files are covered by its own id only.
func TestDiscoverCoversAGoPackageFileByEachPackageThatDependsOnIt(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/go.mod":                  "module example.com/nevr/tools\n\ngo 1.22\n",
		"tools/internal/base/base.go":   "package base\n",
		"tools/internal/mid/mid.go":     "package mid\n\nimport _ \"example.com/nevr/tools/internal/base\"\n",
		"tools/internal/top/top.go":     "package top\n\nimport _ \"example.com/nevr/tools/internal/mid\"\n",
		"tools/internal/alone/alone.go": "package alone\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{"go:internal/base", "go:internal/mid", "go:internal/top"} {
		if got := cov["tools/internal/base/base.go"]; !slices.Contains(got, id) {
			t.Errorf("base.go is covered by %v, want %s (it depends on base, directly or through mid)", got, id)
		}
	}
	if got := cov["tools/internal/alone/alone.go"]; slices.Contains(got, "go:internal/top") {
		t.Errorf("alone.go is covered by %v: no package that imports it is in the fixture", got)
	}
}

// go.mod and go.sum are covered by every Go package (the current map's goPackages). Red first: they are covered by nothing.
func TestDiscoverCoversGoModWithEveryGoPackage(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/go.mod":                  "module example.com/nevr/tools\n\ngo 1.22\n",
		"tools/internal/base/base.go":   "package base\n",
		"tools/internal/alone/alone.go": "package alone\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{"go:internal/base", "go:internal/alone"} {
		if got := cov["tools/go.mod"]; !slices.Contains(got, id) {
			t.Errorf("tools/go.mod is covered by %v, want %s", got, id)
		}
	}
}

// A file under a package's testdata is covered by the package, though the package's own files are the .go files directly in
// it (the current map's goPackages). Red first: testdata files are not Go files and are covered by nothing.
func TestDiscoverCoversATestdataFileWithItsPackage(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/go.mod":                         "module example.com/nevr/tools\n\ngo 1.22\n",
		"tools/internal/base/base.go":          "package base\n",
		"tools/internal/base/testdata/in.json": "{}\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/internal/base/testdata/in.json"]; !slices.Contains(got, "go:internal/base") {
		t.Errorf("testdata/in.json is covered by %v, want go:internal/base", got)
	}
}

// A Go package's text names a tracked file by its path, and the package covers that file (the references rule over each
// package's .go files, the current map's goPackages). Red first: packages name nothing.
func TestDiscoverCoversAFileAGoPackageNames(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/go.mod":                    "module example.com/nevr/tools\n\ngo 1.22\n",
		"tools/internal/gen/gen.go":       "package gen\n\nconst Input = \"tools/internal/base/fixture.txt\"\n",
		"tools/internal/base/fixture.txt": "x\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/internal/base/fixture.txt"]; !slices.Contains(got, "go:internal/gen") {
		t.Errorf("fixture.txt is covered by %v, want go:internal/gen (the package names it)", got)
	}
}

// The log-rules check reads the files its own text names, and each of them is covered by log-rules (the current map's log-rules
// rule, which names tools/verify_log_rules.py). Red first: nothing reads that check's text yet.
func TestDiscoverGivesTheFilesTheLogRulesCheckNamesTheLogRulesCheck(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/verify_log_rules.py":   "RULE_FILE = \"src/runtime/log/fixture.cpp\"\n",
		"src/runtime/log/fixture.cpp": "",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["src/runtime/log/fixture.cpp"]; !slices.Contains(got, "log-rules") {
		t.Errorf("fixture.cpp is covered by %v, want log-rules (the log-rules check names it)", got)
	}
}

// A new file under docs/ needs no row and no test-map run: discovery gives it the documentation checks (#2881; a docs/adr file with no
// row once failed the map's coverage check at the fold). Red under a mutant that drops the
// docs/ rule, as the rule was in place before this test.
func TestDiscoverCoversANewDocumentUnderDocsWithNoRow(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"docs/adr/0052-in-game-harness.md": "# ADR 0052\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	got := cov["docs/adr/0052-in-game-harness.md"]
	for _, id := range []string{"doc-paths", "go:cmd/one-home"} {
		if !slices.Contains(got, id) {
			t.Errorf("a new ADR under docs/ is covered by %v, want %s with no row", got, id)
		}
	}
}

// A file a fixed rule names is covered by the rule's tests with no map row, and a file in a directory no rule names is not:
// a new file under tests/system/ or release-headlines/ is found from the tree (#2881).
func TestDiscoverCoversAFileAFixedRuleNamesWithNoRow(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tests/system/new_test.go":           "package system\n",
		"release-headlines/1.md":             "headline\n",
		"tools/quest_apk_patch_map.tsv":      "a\tb\n",
		"tools/quest_autopilot_routes/a.txt": "a\n",
		"installer/src/new.rs":               "fn main() {}\n",
	})
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	for file, want := range map[string][]string{
		"tests/system/new_test.go":           {"just:test-system-short"},
		"release-headlines/1.md":             {"pytest:test_package_release", "pytest:test_release_headlines", "pytest:test_release_train"},
		"tools/quest_apk_patch_map.tsv":      {"pytest:test_quest_apk_patch_map"},
		"tools/quest_autopilot_routes/a.txt": {"just:test-quest-autopilot", "pytest:test_quest_autopilot_run"},
	} {
		for _, id := range want {
			if !slices.Contains(cov[file], id) {
				t.Errorf("%s is covered by %v, want %s", file, cov[file], id)
			}
		}
	}
	if got := cov["installer/src/new.rs"]; len(got) != 0 {
		t.Errorf("a file whose tests a build tree adds to (so no fixed rule of discovery names it)  is covered by %v", got)
	}
}

// git runs a git command in root with a fixed identity, failing the test when it fails.
func git(t *testing.T, root string, args ...string) {
	t.Helper()
	full := append([]string{"-C", root, "-c", "user.name=nevr-test", "-c", "user.email=test@example.invalid", "-c", "commit.gpgsign=false"}, args...)
	if out, err := exec.Command("git", full...).CombinedOutput(); err != nil {
		t.Fatalf("git %v: %v: %s", args, err, out)
	}
}

// A file the working tree no longer has is covered as it was at the revision: the package's id and each package that depends on
// it, so the deletion of the file selects what the file selected (#2881, the gone-path rule). Red first: DiscoverAt reads nothing.
func TestDiscoverAtCoversAFileTheWorkingTreeNoLongerHas(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/go.mod":                "module example.com/nevr/tools\n\ngo 1.22\n",
		"tools/internal/base/base.go": "package base\n",
		"tools/internal/top/top.go":   "package top\n\nimport _ \"example.com/nevr/tools/internal/base\"\n",
	})
	git(t, root, "commit", "-q", "-m", "base")
	git(t, root, "rm", "-q", "tools/internal/base/base.go")
	git(t, root, "commit", "-q", "-m", "delete a file of the package")
	now, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := now["tools/internal/base/base.go"]; len(got) != 0 {
		t.Fatalf("the working tree covers the deleted file by %v; the case proves nothing", got)
	}
	at, err := DiscoverAt(root, "HEAD~1", t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{"go:internal/base", "go:internal/top"} {
		if got := at["tools/internal/base/base.go"]; !slices.Contains(got, id) {
			t.Errorf("at HEAD~1, base.go is covered by %v, want %s", got, id)
		}
	}
}

// A tracked pytest file that is gone from the working tree (deleted, not yet staged) does not stop the discovery of the walks:
// the other tests' walks are still read (#2881, review finding). Red first: the read of the missing file fails the run.
func TestDiscoverWalkScannersSkipsATrackedFileTheWorkingTreeLacks(t *testing.T) {
	t.Parallel()
	const head = "from pathlib import Path\n\nROOT = Path(__file__).resolve().parents[2]\n\n"
	root := newRepo(t, map[string]string{
		"tools/tests/test_walks_src.py": head + "def test_a():\n    for p in (ROOT / \"src\").rglob(\"*.cpp\"):\n        pass\n",
		"tools/tests/test_gone.py":      "def test_gone():\n    pass\n",
	})
	if err := os.Remove(filepath.Join(root, "tools", "tests", "test_gone.py")); err != nil {
		t.Fatal(err)
	}
	got, err := DiscoverWalkScanners(root)
	if err != nil {
		t.Fatalf("a tracked file the working tree lacks stopped the discovery: %v", err)
	}
	if len(got) != 1 || got[0].Name != "walk-test_walks_src" {
		t.Errorf("scanners = %+v, want only walk-test_walks_src", got)
	}
}

// A tracked file that is gone from the working tree (deleted, not yet staged) does not stop Discover: it reads every tracked
// file of the kinds it covers, and a missing one has nothing to read (#2881, the sibling of the walk reader's skip).
func TestDiscoverSkipsATrackedFileTheWorkingTreeLacks(t *testing.T) {
	t.Parallel()
	root := newRepo(t, map[string]string{
		"tools/tests/test_gone.py":    "def test_gone():\n    pass\n",
		"tools/tests/test_kept.py":    "def test_kept():\n    pass\n",
		"tools/internal/gone/gone.go": "package gone\n",
		"tools/internal/kept/kept.go": "package kept\n",
		"tools/verify_log_rules.py":   "FILES = ['tools/tests/test_kept.py']\n",
		"src/runtime/CMakeLists.txt":  "file(GLOB S *.cpp)\n",
		"src/runtime/gone.cpp":        "",
		"src/runtime/kept.cpp":        "",
		"tools/go.mod":                "module example.com/nevr/tools\n\ngo 1.22\n",
	})
	for _, f := range []string{"tools/tests/test_gone.py", "tools/internal/gone/gone.go", "src/runtime/gone.cpp"} {
		if err := os.Remove(filepath.Join(root, filepath.FromSlash(f))); err != nil {
			t.Fatal(err)
		}
	}
	cov, err := Discover(root)
	if err != nil {
		t.Fatalf("a tracked file the working tree lacks stopped the discovery: %v", err)
	}
	if !slices.Contains(cov["tools/tests/test_kept.py"], "pytest:test_kept") {
		t.Errorf("the kept test is covered by %v", cov["tools/tests/test_kept.py"])
	}
}
