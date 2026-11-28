package policy

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"reflect"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// movedBlockDirs are the four directories a moved block may land in: the ADR cut's rule Q3 (the cut tree in
// .claude/skills/adr-writing, section 3) gives a spec to docs/reference, a procedure to docs/runbooks, a measurement
// to docs/audits and a design to docs/design. Any other directory is a placement the cut's rules do not name.
var movedBlockDirs = []string{"docs/reference/", "docs/runbooks/", "docs/audits/", "docs/design/"}

// movedFromMarker opens a moved block in the file it was moved to: "<!-- moved from ADR NNNN, lines a-b (Qn): reason -->".
const movedFromMarker = "<!-- moved from ADR "

// movedPointer is the line an ADR leaves where a block was: "Moved: `docs/...`" (adr-writing, section 2).
var movedPointer = regexp.MustCompile("(?m)^Moved: `([^`]+)`")

// hasMovedFromMarker reports whether a file's text holds a moved block's marker.
func hasMovedFromMarker(text string) bool {
	return strings.Contains(text, movedFromMarker)
}

// movedPointerTargets returns the target paths of an ADR's Moved: lines, in order.
func movedPointerTargets(adr string) []string {
	var targets []string
	for _, m := range movedPointer.FindAllStringSubmatch(adr, -1) {
		targets = append(targets, m[1])
	}
	return targets
}

// inMovedBlockDirs reports whether the repo-relative, slash-separated path rel is under one of the four destination
// directories.
func inMovedBlockDirs(rel string) bool {
	for _, dir := range movedBlockDirs {
		if strings.HasPrefix(rel, dir) {
			return true
		}
	}
	return false
}

// movedBlockOutside returns the files that are not under one of the four destination directories.
func movedBlockOutside(files []string) []string {
	var outside []string
	for _, f := range files {
		if !inMovedBlockDirs(f) {
			outside = append(outside, f)
		}
	}
	return outside
}

// movedBlockDuplicates returns one line per set of two or more files with identical bytes, the files sorted, the sets
// sorted: "sha256 <hash>: <file>, <file>".
func movedBlockDuplicates(contents map[string]string) []string {
	byHash := map[string][]string{}
	for name, text := range contents {
		sum := sha256.Sum256([]byte(text))
		h := hex.EncodeToString(sum[:])
		byHash[h] = append(byHash[h], name)
	}
	var dups []string
	for h, files := range byHash {
		if len(files) > 1 {
			sort.Strings(files)
			dups = append(dups, fmt.Sprintf("sha256 %s: %s", h, strings.Join(files, ", ")))
		}
	}
	sort.Strings(dups)
	return dups
}

// movedBlockFiles reads the repository: the Markdown files under docs/ that carry a moved-block marker, and every
// target an ADR's Moved: line names. A pointer whose target does not exist fails the test: the ADR would point at
// nothing. The returned paths are repo-relative and slash-separated, sorted.
func movedBlockFiles(t *testing.T, root string) []string {
	t.Helper()
	seen := map[string]bool{}
	err := filepath.WalkDir(filepath.Join(root, "docs"), func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() || !strings.HasSuffix(path, ".md") {
			return nil
		}
		data, readErr := os.ReadFile(path)
		if readErr != nil {
			return readErr
		}
		if hasMovedFromMarker(string(data)) {
			rel, relErr := filepath.Rel(root, path)
			if relErr != nil {
				return relErr
			}
			seen[filepath.ToSlash(rel)] = true
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	adrs, err := filepath.Glob(filepath.Join(root, "docs", "adr", "*.md"))
	if err != nil {
		t.Fatal(err)
	}
	for _, adr := range adrs {
		data, readErr := os.ReadFile(adr)
		if readErr != nil {
			t.Fatal(readErr)
		}
		for _, target := range movedPointerTargets(string(data)) {
			if _, statErr := os.Stat(filepath.Join(root, filepath.FromSlash(target))); statErr != nil {
				t.Errorf("%s points at %s, which does not exist", filepath.ToSlash(strings.TrimPrefix(adr, root+string(filepath.Separator))), target)
			}
			seen[target] = true
		}
	}
	files := make([]string, 0, len(seen))
	for f := range seen {
		files = append(files, f)
	}
	sort.Strings(files)
	return files
}

// TestMovedBlockPointerTargets pins how an ADR's Moved: line is read: the backticked path, and nothing else.
func TestMovedBlockPointerTargets(t *testing.T) {
	adr := "Status: accepted.\nMoved: `docs/reference/a.md`.\nsee Moved: `docs/x.md` in prose, not a pointer\nMoved: `docs/audits/b.md`.\n"
	want := []string{"docs/reference/a.md", "docs/audits/b.md"}
	if got := movedPointerTargets(adr); !reflect.DeepEqual(got, want) {
		t.Errorf("movedPointerTargets = %q, want %q", got, want)
	}
}

// TestMovedBlockMarker pins the marker a moved block opens with.
func TestMovedBlockMarker(t *testing.T) {
	if !hasMovedFromMarker("<!-- moved from ADR 0050, lines 303-329 (Q3): Layout rules -->\n- rule\n") {
		t.Error("a file that opens with the moved-from marker is not read as a moved block")
	}
	if hasMovedFromMarker("# Headset sheet\n\nno marker here\n") {
		t.Error("a file without the marker is read as a moved block")
	}
}

// TestMovedBlockDirs pins the four destination directories with a fixture of allowed and refused paths.
func TestMovedBlockDirs(t *testing.T) {
	for _, ok := range []string{"docs/reference/a.md", "docs/runbooks/b.md", "docs/audits/c.md", "docs/design/d.md"} {
		if !inMovedBlockDirs(ok) {
			t.Errorf("%q is refused, but is a destination directory", ok)
		}
	}
	for _, bad := range []string{"docs/standards/combat-component-layout.md", "docs/testing/quest-texture-quality-headset-sheet.md", "docs/standards/reference/x.md", "old/docs/reference/a.md"} {
		if inMovedBlockDirs(bad) {
			t.Errorf("%q is accepted, but is not a destination directory", bad)
		}
	}
	want := []string{"docs/standards/a.md", "docs/testing/b.md"}
	if got := movedBlockOutside([]string{"docs/reference/x.md", "docs/standards/a.md", "docs/design/y.md", "docs/testing/b.md"}); !reflect.DeepEqual(got, want) {
		t.Errorf("movedBlockOutside = %q, want %q", got, want)
	}
}

// TestMovedBlockDuplicates pins the duplicate check: two identical files are a set, three are one set, distinct files
// are not a set.
func TestMovedBlockDuplicates(t *testing.T) {
	if got := movedBlockDuplicates(map[string]string{"a.md": "x", "b.md": "x", "c.md": "y"}); len(got) != 1 {
		t.Errorf("two identical files gave %d sets, want 1: %q", len(got), got)
	}
	if got := movedBlockDuplicates(map[string]string{"a.md": "x", "b.md": "x", "c.md": "x"}); len(got) != 1 {
		t.Errorf("three identical files gave %d sets, want 1: %q", len(got), got)
	}
	if got := movedBlockDuplicates(map[string]string{"a.md": "x", "b.md": "y", "c.md": "z"}); len(got) != 0 {
		t.Errorf("distinct files gave sets: %q", got)
	}
}

// TestMovedBlockTargetsAreTheFourDirectories refuses a moved block placed anywhere but the four destination directories.
func TestMovedBlockTargetsAreTheFourDirectories(t *testing.T) {
	root := repoRoot(t)
	if outside := movedBlockOutside(movedBlockFiles(t, root)); len(outside) > 0 {
		t.Fatalf("moved blocks outside the four destination directories (%s):\n%s",
			strings.Join(movedBlockDirs, ", "), strings.Join(outside, "\n"))
	}
}

// TestMovedBlocksHaveNoDuplicateBytes refuses two moved blocks with the same bytes: one fact has one home (ADR cut Q2).
func TestMovedBlocksHaveNoDuplicateBytes(t *testing.T) {
	root := repoRoot(t)
	contents := map[string]string{}
	for _, rel := range movedBlockFiles(t, root) {
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(rel)))
		if err != nil {
			t.Fatal(err)
		}
		contents[rel] = string(data)
	}
	if dups := movedBlockDuplicates(contents); len(dups) > 0 {
		t.Fatalf("moved blocks with identical bytes (one fact, one home):\n%s", strings.Join(dups, "\n"))
	}
}
