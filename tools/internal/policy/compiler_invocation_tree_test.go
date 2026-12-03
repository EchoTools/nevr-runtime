package policy

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// compilerFreeFiles are the files of ADR 0041's V1 scope that hold no compiler or linker command (rule 3): the justfile's
// recipes, and the Quest combat module checks, which read and run what the preset combat-checks-arm64
// (src/quest/combat/check/CMakePresets.json) builds (rule 4).
var compilerFreeFiles = []string{"justfile", "src/quest/combat/check/*.sh"}

// compilerNameOnly are the V1 hits in those files that name a compiler and run none, each with its reason (ADR 0041,
// "Finding a violation": a hit that only names the compiler is read and not counted). A line is excused only when it
// holds one of these texts.
var compilerNameOnly = map[string]string{
	// rule 5: the Rust installer is built by Cargo; the variable tells Cargo which linker the target uses.
	"CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=x86_64-w64-mingw32-gcc {{ gate }} cargo build": "Cargo's linker variable",
}

// TestRecipesAndCombatChecksInvokeNoCompiler holds compilerFreeFiles to ADR 0041 rule 3 with its own V1 search: every
// line V1 flags is a comment or a compilerNameOnly line. Compiling is a CMake target's (rule 1).
func TestRecipesAndCombatChecksInvokeNoCompiler(t *testing.T) {
	root := repoRoot(t)
	files := 0
	for _, pattern := range compilerFreeFiles {
		matches, err := filepath.Glob(filepath.Join(root, filepath.FromSlash(pattern)))
		if err != nil {
			t.Fatal(err)
		}
		if len(matches) == 0 {
			t.Fatalf("%s matches no file: this test no longer checks it", pattern)
		}
		for _, path := range matches {
			files++
			data, err := os.ReadFile(path)
			if err != nil {
				t.Fatal(err)
			}
			rel, _ := filepath.Rel(root, path)
			for i, line := range strings.Split(string(data), "\n") {
				if !CompilerInvocation(line) || strings.HasPrefix(strings.TrimSpace(line), "#") || nameOnly(line) {
					continue
				}
				t.Errorf("%s:%d invokes a compiler (ADR 0041 rule 3; build it with a CMake target): %s", filepath.ToSlash(rel), i+1, strings.TrimSpace(line))
			}
		}
	}
	if files < len(compilerFreeFiles) {
		t.Fatalf("read %d files, want at least %d", files, len(compilerFreeFiles))
	}
}

func nameOnly(line string) bool {
	for text := range compilerNameOnly {
		if strings.Contains(line, text) {
			return true
		}
	}
	return false
}
