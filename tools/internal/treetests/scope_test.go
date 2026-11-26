package treetests

import "testing"

// Scope names the paths discovery is the test map for (nevr-pm's ruling on #2881): a Go file under tools/, a pytest file under
// tools/tests, and a root documentation file. Every other path stays with the committed map. RootDocument names the root
// documentation files, which get the documentation checks only. Red first: neither is defined yet.
func TestScopeNamesTheGoPytestAndRootDocumentPaths(t *testing.T) {
	t.Parallel()
	in := []string{"tools/internal/x/y.go", "tools/tests/test_a.py", "docs/a.md", "AGENTS.md", ".claude/skills/s/SKILL.md"}
	out := []string{"src/a/x.cpp", "tools/y.py", "tools/internal/x/testdata/in.go", "CMakeLists.txt", "docs/a.png"}
	for _, f := range in {
		if !Scope(f) {
			t.Errorf("Scope(%s) = false, want true", f)
		}
	}
	for _, f := range out {
		if Scope(f) {
			t.Errorf("Scope(%s) = true, want false (the committed map keeps it)", f)
		}
	}
	for _, f := range []string{"docs/a.md", "AGENTS.md", ".claude/skills/s/SKILL.md"} {
		if !RootDocument(f) {
			t.Errorf("RootDocument(%s) = false, want true", f)
		}
	}
	if RootDocument("tools/internal/x/y.go") {
		t.Error("a Go file is not a root documentation file")
	}
}

// A file a fixed rule names is in discovery's scope; a build file the generator's own rows cover, and a source, are not.
func TestScopeTakesTheFilesAFixedRuleNames(t *testing.T) {
	t.Parallel()
	for file, want := range map[string]bool{
		"installer/src/new.rs":               true,
		"tests/system/x_test.go":             true,
		"release-headlines/1.md":             true,
		"tools/quest_autopilot_routes/a.txt": true,
		"src/runtime/CMakeLists.txt":         false,
		"CMakeLists.txt":                     false,
		"src/runtime/host/exports.def":       false,
		"src/runtime/patch/x.cpp":            false,
	} {
		if got := Scope(file); got != want {
			t.Errorf("Scope(%q) = %v, want %v", file, got, want)
		}
	}
}
