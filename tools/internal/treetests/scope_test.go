package treetests

import "testing"

// Scope names the paths discovery is the test map for (#2881): a Go file under tools/, a pytest file under
// tools/tests, and a root documentation file. Every other path stays with the committed map. RootDocument names the root
// documentation files, which get the documentation checks. Red first: neither is defined yet.
func TestScopeNamesTheGoPytestAndRootDocumentPaths(t *testing.T) {
	t.Parallel()
	in := []string{"tools/internal/x/y.go", "tools/tests/test_a.py", "docs/a.md", "AGENTS.md", ".claude/skills/s/SKILL.md"}
	out := []string{"src/a/x.cpp", "tools/y.py", "tools/internal/x/testdata/in.go", "CMakeLists.txt", "third_party/lib/new.c"}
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
		"installer/src/new.rs":               false,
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

// A file whose kind has a reason of no test, and that no build tree can give tests, is in discovery's scope: having none is a
// fact of the tree. A kind a build tree can add tests to (a third-party source, an SDK header for PC plugins) is not, and neither is
// any path inside a C++ source tree (src/, sdk/, third_party/, extern/), whatever its kind: the Quest build lists
// src/quest/combat/README.md as an input of a test (#2881).
func TestScopeTakesTheFilesWhoseKindHasNoTestAndNoBuildTreeChangesThat(t *testing.T) {
	t.Parallel()
	for file, want := range map[string]bool{
		".github/workflows/new.yml":        true,
		"certs/new-ca.sh":                  true,
		"README.md":                        true,
		"src/quest/notes/README.md":        false,
		"sdk/include/nevr/pc/README.md":    false,
		"notes/README.md":                  true,
		"tools/echomod/new_tool.py":        true,
		"docs/reference/new-data.json":     true,
		".clang-format":                    true,
		"LICENSE":                          true,
		"third_party/monocypher/src/new.c": false,
		"sdk/include/nevr/pc/new_header.h": false,
		"src/runtime/patch/new.cpp":        false,
		"elsewhere/new.txt":                false,
	} {
		if got := Scope(file); got != want {
			t.Errorf("Scope(%q) = %v, want %v", file, got, want)
		}
	}
}

// The reason a file with no test has is the first row that matches it, in the table's order, and a file of no kind has none.
func TestReasonForIsTheFirstMatchingRow(t *testing.T) {
	t.Parallel()
	for file, want := range map[string]string{
		".claude/skills/x/SKILL.md": "agent instructions: no test of its own; the Markdown scanners (one-home, doc-paths) read it",
		"docs/x.md":                 "documentation: only the scanners read it",
		"docs/x.png":                "documentation: no test of its own; the Markdown scanners (one-home, doc-paths) read it",
		".github/workflows/x.yml":   "GitHub configuration: no test reads this file",
		"third_party/a/b.c":         "a vendored third-party notice: no test reads it",
		"LICENSE":                   "repository metadata: no test reads this file",
	} {
		got, ok := ReasonFor(file)
		if !ok || got != want {
			t.Errorf("ReasonFor(%q) = %q, %v; want %q", file, got, ok, want)
		}
	}
	if got, ok := ReasonFor("src/x.cpp"); ok {
		t.Errorf("ReasonFor(src/x.cpp) = %q, want no reason", got)
	}
}
