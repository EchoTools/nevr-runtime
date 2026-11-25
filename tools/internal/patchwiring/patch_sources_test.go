package patchwiring

import (
	"fmt"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// #2835: PATCHES_SOURCES lists each source once. CMake builds a source listed twice once (one compile edge in the nevr_runtime
// target), so a repeated entry says a file is built twice when it is built once, and a later edit can remove one copy believing
// it removes the file. tools/verify_patch_source_inventory.py refuses a repeated patch/ entry only; these cases cover every
// entry of the list.

const (
	patchSourcesCMake        = "src/runtime/CMakeLists.txt"
	patchSourcesOpenPattern  = `^\s*set\s*\(\s*PATCHES_SOURCES\b`
	patchSourcesClosePattern = `^\s*\)\s*$`
	patchSourcesEntryPattern = `^\s*"([^"\n]+)"`
	patchSourcesMinRepeats   = 2
	patchSourcesNoList       = "no entries in set(PATCHES_SOURCES ...)"
	patchSourcesFixture      = "combat/a.cpp"
	patchSourcesOther        = "combat/b.cpp"
	patchSourcesLater        = "combat/c.cpp"
)

type patchSourceEntry struct {
	name string
	line int
}

// patchSourceEntries returns the quoted entries of the set(PATCHES_SOURCES ...) block, in order, each with its 1-based line.
// A comment line is not an entry, and the block ends at its first line that is only a closing parenthesis.
func patchSourceEntries(text string) []patchSourceEntry {
	opener := regexp.MustCompile(patchSourcesOpenPattern)
	closer := regexp.MustCompile(patchSourcesClosePattern)
	entry := regexp.MustCompile(patchSourcesEntryPattern)
	var out []patchSourceEntry
	inBlock := false
	for i, ln := range strings.Split(text, "\n") {
		if !inBlock {
			inBlock = opener.MatchString(ln)
			continue
		}
		if closer.MatchString(ln) {
			break
		}
		if m := entry.FindStringSubmatch(ln); m != nil {
			out = append(out, patchSourceEntry{name: m[1], line: i + 1})
		}
	}
	return out
}

// patchSourceProblems returns one message when the text holds no list, and one for each entry listed more than once, naming the
// entry and every line that lists it, in the order the entries first appear.
func patchSourceProblems(text string) []string {
	if len(patchSourceEntries(text)) == 0 {
		return []string{patchSourcesNoList}
	}
	var order []string
	at := map[string][]int{}
	for _, e := range patchSourceEntries(text) {
		if _, seen := at[e.name]; !seen {
			order = append(order, e.name)
		}
		at[e.name] = append(at[e.name], e.line)
	}
	var out []string
	for _, name := range order {
		lines := at[name]
		if len(lines) < patchSourcesMinRepeats {
			continue
		}
		out = append(out, fmt.Sprintf("PATCHES_SOURCES lists %q %d times, at lines %s", name, len(lines), joinInts(lines)))
	}
	return out
}

func joinInts(ns []int) string {
	parts := make([]string, 0, len(ns))
	for _, n := range ns {
		parts = append(parts, strconv.Itoa(n))
	}
	return strings.Join(parts, ", ")
}

// entryLines is the oracle for the expected lines of a fixture: the 1-based lines whose trimmed text is the quoted entry.
func entryLines(text, entry string) []int {
	var out []int
	for i, ln := range strings.Split(text, "\n") {
		if strings.TrimSpace(ln) == `"`+entry+`"` {
			out = append(out, i+1)
		}
	}
	return out
}

// wantRepeat builds the expected message with its own formatting, not joinInts, so a change to the production join is seen.
func wantRepeat(text, entry string) string {
	lines := entryLines(text, entry)
	parts := make([]string, 0, len(lines))
	for _, n := range lines {
		parts = append(parts, strconv.Itoa(n))
	}
	return fmt.Sprintf("PATCHES_SOURCES lists %q %d times, at lines %s", entry, len(lines), strings.Join(parts, ", "))
}

func joinFixture(lines ...string) string {
	return strings.Join(lines, "\n")
}

func assertRepeats(t *testing.T, text string, want []string) {
	t.Helper()
	got := patchSourceProblems(text)
	if strings.Join(got, "\n") != strings.Join(want, "\n") {
		t.Errorf("repeated entries:\n got: %q\nwant: %q", got, want)
	}
}

func TestPatchSourcesListsEachSourceOnce(t *testing.T) {
	t.Parallel()
	text := read(t, patchSourcesCMake)
	for _, msg := range patchSourceProblems(text) {
		t.Errorf("%s: %s", patchSourcesCMake, msg)
	}
}

func TestARepeatedEntryIsNamedWithBothLines(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(PATCHES_SOURCES",
		"    \""+patchSourcesFixture+"\"",
		"    \""+patchSourcesOther+"\"",
		"    \""+patchSourcesFixture+"\"",
		")",
	)
	assertRepeats(t, text, []string{wantRepeat(text, patchSourcesFixture)})
}

func TestAnEntryListedThreeTimesNamesAllThreeLines(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(PATCHES_SOURCES",
		"    \""+patchSourcesFixture+"\"",
		"    \""+patchSourcesFixture+"\"",
		"    \""+patchSourcesFixture+"\"",
		")",
	)
	assertRepeats(t, text, []string{wantRepeat(text, patchSourcesFixture)})
}

func TestADistinctListIsClean(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(PATCHES_SOURCES",
		"    \""+patchSourcesFixture+"\"",
		"    \""+patchSourcesOther+"\"",
		")",
	)
	assertRepeats(t, text, nil)
}

func TestRepeatsOutsideThePatchesSourcesBlockAreNotReported(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(OTHER_SOURCES",
		"    \""+patchSourcesFixture+"\"",
		"    \""+patchSourcesFixture+"\"",
		")",
		"set(PATCHES_SOURCES",
		"    \""+patchSourcesOther+"\"",
		")",
		"set(LATER_SOURCES",
		"    \""+patchSourcesLater+"\"",
		"    \""+patchSourcesLater+"\"",
		")",
	)
	assertRepeats(t, text, nil)
}

func TestATextWithNoListIsAProblem(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(OTHER_SOURCES",
		"    \""+patchSourcesFixture+"\"",
		")",
	)
	assertRepeats(t, text, []string{patchSourcesNoList})
}

func TestACommentLineIsNotAnEntry(t *testing.T) {
	t.Parallel()
	text := joinFixture(
		"set(PATCHES_SOURCES",
		"    # \""+patchSourcesFixture+"\" was here",
		"    \""+patchSourcesFixture+"\"",
		")",
	)
	assertRepeats(t, text, nil)
}
