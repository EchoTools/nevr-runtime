package treetests

import (
	"os"
	"path/filepath"
	"slices"
	"testing"
)

// A new test file in an existing Go package is found from the tree: the package's files and its test id are read from the
// directory, with no index file written. Red first: the stub returns nothing.
func TestDiscoverFindsANewGoTestFileWithNoIndexEdit(t *testing.T) {
	t.Parallel()
	root := t.TempDir()
	pkg := filepath.Join(root, "tools", "internal", "fixture")
	if err := os.MkdirAll(pkg, 0o755); err != nil {
		t.Fatal(err)
	}
	for name, text := range map[string]string{
		"fixture.go":      "package fixture\n",
		"fixture_test.go": "package fixture\n",
	} {
		if err := os.WriteFile(filepath.Join(pkg, name), []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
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
// Red first: the discovery reads Go packages only.
func TestDiscoverFindsANewPytestFileWithNoIndexEdit(t *testing.T) {
	t.Parallel()
	root := t.TempDir()
	dir := filepath.Join(root, "tools", "tests")
	if err := os.MkdirAll(dir, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, "test_fixture.py"), []byte("def test_fixture():\n    pass\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	cov, err := Discover(root)
	if err != nil {
		t.Fatal(err)
	}
	if got := cov["tools/tests/test_fixture.py"]; !slices.Contains(got, "pytest:test_fixture") {
		t.Errorf("tools/tests/test_fixture.py is covered by %v, want pytest:test_fixture", got)
	}
}

// A source the directory's CMakeLists globs is covered by the build, with no edit to any index: a file added later is
// found, and a file the directory's REMOVE_ITEM line excludes is not. Red first: the discovery does not read CMake yet.
func TestDiscoverFindsAGlobbedRuntimeSourceWithNoEdit(t *testing.T) {
	t.Parallel()
	root := t.TempDir()
	dir := filepath.Join(root, "src", "runtime", "fixture")
	if err := os.MkdirAll(dir, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(root, "tools"), 0o755); err != nil {
		t.Fatal(err)
	}
	cmake := "file(GLOB NEVR_RUNTIME_FIXTURE_SOURCES CONFIGURE_DEPENDS \"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp\")\n" +
		"list(REMOVE_ITEM NEVR_RUNTIME_FIXTURE_SOURCES \"${CMAKE_CURRENT_SOURCE_DIR}/dropped.cpp\")\n" +
		"target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_FIXTURE_SOURCES})\n"
	files := map[string]string{"CMakeLists.txt": cmake, "kept.cpp": "", "dropped.cpp": ""}
	for name, text := range files {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	// added after the CMake was written, with no edit to it
	if err := os.WriteFile(filepath.Join(dir, "added.cpp"), []byte(""), 0o644); err != nil {
		t.Fatal(err)
	}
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
