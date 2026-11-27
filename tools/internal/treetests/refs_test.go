package treetests

import (
	"math/rand"
	"path"
	"strings"
	"testing"
)

// refsOfNaive is the references rule as it was first written: one scan of the text for each tracked file and each directory. It is
// the oracle of the matcher that replaced it (refs.go), which must give the same files for every text.
func refsOfNaive(text string, tracked []string) map[string]bool {
	hit := map[string]bool{}
	known := map[string]bool{}
	baseCount := map[string]int{}
	for _, f := range tracked {
		known[f] = true
		baseCount[path.Base(f)]++
	}
	dirs := map[string]bool{}
	for _, f := range tracked {
		for d := path.Dir(f); strings.Contains(d, "/"); d = path.Dir(d) {
			dirs[d] = true
		}
	}
	underOf := func(dir string) {
		for _, f := range tracked {
			if strings.HasPrefix(f, dir+"/") {
				hit[f] = true
			}
		}
	}
	for _, f := range tracked {
		if strings.Contains(text, f) {
			hit[f] = true
			continue
		}
		b := path.Base(f)
		if baseCount[b] == 1 && len(b) >= minUniqueBasename &&
			(strings.Contains(text, `"`+b+`"`) || strings.Contains(text, "'"+b+"'") || strings.Contains(text, "/"+b)) {
			hit[f] = true
		}
	}
	for d := range dirs {
		if strings.Contains(text, `"`+d+`"`) || strings.Contains(text, "'"+d+"'") {
			underOf(d)
		}
	}
	for _, chain := range chainRe.FindAllString(text, -1) {
		var parts []string
		for _, p := range quotedPartRe.FindAllStringSubmatch(chain, -1) {
			parts = append(parts, p[1])
		}
		for i := range parts {
			p := strings.Join(parts[i:], "/")
			if known[p] {
				hit[p] = true
			} else if dirs[p] {
				underOf(p)
			}
		}
	}
	return hit
}

// The seeded run of TestRefsOfGivesTheFilesTheNaiveScanGives: its seed, how many texts it builds, the most pieces in one text, and the
// number of separators it chooses from.
const (
	refsFuzzSeed       = 20261127
	refsFuzzTexts      = 400
	refsFuzzMaxPieces  = 12
	refsFuzzSeparators = 5
)

// The matcher gives the same files as the oracle for texts built from the pieces a real text holds: whole paths, unique and shared
// basenames, short basenames, quoted directories, chains of quoted parts, near misses and filler. A seeded run, so a failure
// repeats.
func TestRefsOfGivesTheFilesTheNaiveScanGives(t *testing.T) {
	t.Parallel()
	tracked := []string{
		"AGENTS.md", "go.mod", "src/runtime/hook/addresses.h", "src/runtime/hook/patching.h", "src/runtime/patch/mode_patches.cpp",
		"src/quest/hook/addresses.h", "tools/tests/test_alpha.py", "tools/verify_log_rules.py", "tools/internal/x/x.go", "tools/internal/y/x.go",
		"docs/standards/logging.md", "docs/adr/0001-first-decision.md", "docs/adr/0002-second-decision.md", "docs/reference/a.md",
		"a/b/c/d.txt", "a/b/e.txt", "a/b2/f.txt", "installer/src/ffi.rs", "tools/quest_apk_patch_map.tsv",
	}
	pieces := []string{
		"AGENTS.md", `"AGENTS.md"`, "go.mod", "src/runtime/hook/addresses.h", `"addresses.h"`, "/patching.h", `"patching.h"`,
		`"mode_patches.cpp"`, "'mode_patches.cpp'", "x/mode_patches.cpp", "mode_patches", `"x.go"`, "/x.go", `"src/runtime/hook"`,
		"'src/runtime/hook'", `"src/runtime"`, `src/runtime/hook`, `"docs/standards"`, `"docs", "standards", "logging.md"`,
		`"docs" / "adr"`, `"tools", "internal", "x", "x.go"`, `"a", "b", "c", "d.txt"`, `"b", "e.txt"`, `"a/b"`, `"a/b2"`, `a/b`, `"a"`,
		`"installer", "src"`, `'installer/src'`, "quest_apk_patch_map.tsv", `"0001-first-decision.md"`, "test_alpha.py", `"test_alpha.py"`,
		"verify_log_rules.py", "unrelated words and punctuation: ( ) , ; =", "\n", "def test_x():\n    pass\n", `"tools/tests"`,
	}
	rng := rand.New(rand.NewSource(refsFuzzSeed))
	for n := 0; n < refsFuzzTexts; n++ {
		var b strings.Builder
		for i, k := 0, rng.Intn(refsFuzzMaxPieces); i < k; i++ {
			b.WriteString(pieces[rng.Intn(len(pieces))])
			b.WriteString([]string{" ", "\n", ", ", " / ", ""}[rng.Intn(refsFuzzSeparators)])
		}
		text := b.String()
		want, got := refsOfNaive(text, tracked), refsOf(text, tracked)
		if len(want) != len(got) {
			t.Fatalf("text %q: matcher gives %d files, the oracle %d:\n got %v\nwant %v", text, len(got), len(want), got, want)
		}
		for f := range want {
			if !got[f] {
				t.Fatalf("text %q: the oracle gives %s, the matcher does not (got %v)", text, f, got)
			}
		}
	}
}
