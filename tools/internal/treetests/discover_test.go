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
