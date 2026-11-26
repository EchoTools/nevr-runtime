package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path"
	"sort"
	"strings"

	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
	"github.com/EchoTools/nevr-runtime/tools/internal/treetests"
)

// This file is -paths, a mode of -check: it checks the rows of the named paths against the map on disk, with the build
// trees that are present. An id only an absent tree gives is not verified and is named as such; every other difference
// is a failure. The order and the form of a component file are the tracked file's own, so they are checked without any
// tree. The full -check (no -paths) is unchanged.

// pathsSeparator separates the paths named on the command line.
const pathsSeparator = ","

// listFilePrefix is the sign that the -paths value names a file that lists one path to a line.
const listFilePrefix = "@"

// rowRecord is one line of a component file as the generator writes it (testmap's writtenRecord, which is not exported).
type rowRecord struct {
	File  string   `json:"file"`
	Tests []string `json:"tests,omitempty"`
	None  string   `json:"none,omitempty"`
}

// readPaths is the list -paths names: the comma-separated paths of its value, or with a leading "@" the lines of the file
// it names. Blank entries are dropped; a list with no path is an error.
func readPaths(value string) ([]string, error) {
	var raw []string
	if file, ok := strings.CutPrefix(value, listFilePrefix); ok {
		data, err := os.ReadFile(file)
		if err != nil {
			return nil, fmt.Errorf("-paths: %w", err)
		}
		raw = strings.Split(string(data), "\n")
	} else {
		raw = strings.Split(value, pathsSeparator)
	}
	var out []string
	seen := map[string]bool{}
	for _, p := range raw {
		p = strings.TrimSpace(p)
		if p == "" || seen[p] {
			continue
		}
		seen[p] = true
		out = append(out, p)
	}
	if len(out) == 0 {
		return nil, errors.New("-paths names no path")
	}
	return out, nil
}

// rowLine is a record as the generator writes it: one compact JSON object, without the final newline.
func rowLine(r rowRecord) string {
	var b bytes.Buffer
	enc := json.NewEncoder(&b)
	enc.SetEscapeHTML(false)
	_ = enc.Encode(r) // a record of strings and string lists does not fail to encode
	return strings.TrimSuffix(b.String(), "\n")
}

// rawRow is the line of the component file data that holds the record of file, as written; "" when there is none.
func rawRow(data []byte, file string) string {
	for _, line := range strings.Split(string(data), "\n") {
		var r rowRecord
		if json.Unmarshal([]byte(line), &r) == nil && r.File == file {
			return line
		}
	}
	return ""
}

// componentOf is the component of the directory of file, by its name in the parsed map.
func componentOf(tm *testmap.Map, file string) *testmap.Component {
	dir := path.Dir(file)
	if dir == "." {
		dir = ""
	}
	for i := range tm.Components {
		if tm.Components[i].Dir == dir {
			return &tm.Components[i]
		}
	}
	return nil
}

// treeNames is the keys of m in sorted order.
func treeNames[V any](m map[string]V) []string {
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	return keys
}

// pathCheck is what one named path verified, and what it did not.
type pathCheck struct {
	verified []string            // ids of the row the generator also gives
	skipped  map[string][]string // tree -> ids of the row only that absent tree gives
	missing  []string            // ids the generator gives the path that the row lacks
	diffs    []string            // what is wrong, in words; each names its first difference
}

// checkPaths is -check -paths: it checks the rows of g.paths and prints, per path, what it verified, what it skipped
// and what differs. Exit 0 when nothing that can be known without the absent trees differs, exit 1 otherwise.
func (g *generator) checkPaths(tc toolchain, repo string, trees []string, out string) int {
	m, err := newMapper(tc, g.log, repo, trees)
	if err != nil {
		return g.fail(err)
	}
	for _, p := range g.paths {
		if !m.known[p] {
			fmt.Fprintf(g.stderr, "%s: -paths: %s is not a tracked file of the checkout\n", tool, p)
			g.log.Error("check paths", "reason", "untracked", "path", p, "exit", exitCannotMake)
			return exitCannotMake
		}
	}
	m.tolerant = true
	m.note = g.say
	if err := m.cover(); err != nil {
		return g.fail(err)
	}
	files, err := testmap.ReadFiles(out)
	if errors.Is(err, fs.ErrNotExist) {
		fmt.Fprintf(g.stderr, "%s: FAIL -check -paths: %s is missing or incomplete; run just test-map\n", tool, out)
		g.log.Error("check paths", "out", out, "result", "missing", "exit", exitUncovered)
		return exitUncovered
	}
	if err != nil {
		return g.fail(err)
	}
	tm, err := testmap.ParseFiles(files)
	if err != nil {
		fmt.Fprintf(g.stderr, "%s: FAIL -check -paths: the map in %s does not parse: %v\n", tool, out, err)
		g.log.Error("check paths", "out", out, "result", "unparsed", "exit", exitUncovered)
		return exitUncovered
	}
	canon, err := testmap.Encode(tm)
	if err != nil {
		return g.fail(err)
	}
	g.printAbsent(m)
	differ := 0
	var counts pathCounts
	for _, p := range g.paths {
		if testmap.IsMapFile(p) {
			g.say("%s: a file of the map directory, checked by the full -check", p)
			counts.add(categorySkipped)
			continue
		}
		bad, cat := g.checkPath(m, tm, files, canon, p)
		if bad {
			differ++
		}
		counts.add(cat)
	}
	if differ > 0 {
		fmt.Fprintf(g.stderr, "%s: FAIL -check -paths: %d of %d path(s) differ from the generator\n", tool, differ, len(g.paths))
		g.log.Error("check paths", "paths", len(g.paths), "differ", differ, "exit", exitUncovered)
		return exitUncovered
	}
	found := ""
	if counts.discovered > 0 {
		found = fmt.Sprintf(", %d found from the tree (no row)", counts.discovered)
	}
	g.say("-check -paths: %d path(s): %d verified, %d skipped (see above), %d with no test%s",
		len(g.paths), counts.verified, counts.skipped, counts.none, found)
	g.log.Info("check paths", "paths", len(g.paths), "differ", 0, "absent", len(m.absent))
	return 0
}

// The category of a path that does not differ, for the closing line. A path is skipped when any of its ids was not
// verified (its check is incomplete, and the line above it names the ids), else verified when it has an id the
// generator also gives, else it has no test (a file whose row gives a reason).
const (
	categoryVerified = "verified"
	categorySkipped  = "skipped"
	categoryNone     = "none"
	// categoryDiscovered is a path in discovery's scope (treetests.Scope): the tree is its map, so it has no row to check.
	categoryDiscovered = "discovered"
)

// pathCounts counts the paths of a check by category.
type pathCounts struct {
	verified, skipped, none, discovered int
}

// add counts one path of category cat.
func (c *pathCounts) add(cat string) {
	switch cat {
	case categoryVerified:
		c.verified++
	case categoryDiscovered:
		c.discovered++
	case categorySkipped:
		c.skipped++
	default:
		c.none++
	}
}

// categoryOf is the category of a path that does not differ.
func categoryOf(chk pathCheck) string {
	switch {
	case len(chk.skipped) > 0:
		return categorySkipped
	case len(chk.verified) > 0:
		return categoryVerified
	}
	return categoryNone
}

// expectedRow is the row the generator writes for a tracked path with ids: every id the row could hold, verified,
// missing and skipped, in the generator's order (Map.Order). The skipped ids are the ones an absent tree gives.
func expectedRow(tm *testmap.Map, p string, chk pathCheck) string {
	could := append(append(append([]string(nil), chk.verified...), chk.missing...), skippedIDs(chk.skipped)...)
	return rowLine(rowRecord{File: p, Tests: tm.Order(could)})
}

// printAbsent names the trees the check did not have, once, with the recipe that makes each.
func (g *generator) printAbsent(m *mapper) {
	if len(m.absent) == 0 {
		return
	}
	var parts []string
	for _, name := range treeNames(m.absent) {
		parts = append(parts, fmt.Sprintf("%s (%s)", name, m.absent[name]))
	}
	g.say("trees absent (ids only they give are not verified): %s", strings.Join(parts, ", "))
}

// checkPath checks the row of one named path against the generator, printing what it verified and skipped. It reports
// whether the row differs, and the category of the path when it does not.
func (g *generator) checkPath(m *mapper, tm *testmap.Map, files, canon map[string][]byte, p string) (bool, string) {
	// A path in discovery's scope has no row to check: its tests are read from the tree (#2881; testmap.Uncovered
	// leaves the same set to discovery).
	if treetests.Scope(p) {
		g.say("%s: in discovery's scope: its tests are found from the tree, so the map needs no row for it", p)
		return false, categoryDiscovered
	}
	c := componentOf(tm, p)
	name := ""
	if c != nil {
		name = testmap.ComponentFile(c.Name)
	}
	var diffs []string
	if c == nil {
		diffs = append(diffs, "the map has no row for it")
	} else if d := testmap.Diff(map[string][]byte{name: files[name]}, map[string][]byte{name: canon[name]}); d != "" {
		diffs = append(diffs, "its component file is not the generator's form or order: "+d)
	}
	var chk pathCheck
	expected := ""
	cat := categoryNone
	ids, owned := trackedTests(c, p)
	switch {
	case c == nil:
		expected = ""
	case owned:
		chk = compareIDs(m, m.cov.ids(p), ids)
		// The expected row shows a row out of order in the order it should be (expectedRow); the skipped ids are sorted
		// per tree for the skipped line.
		for tree, skip := range chk.skipped {
			chk.skipped[tree] = tm.Order(skip)
		}
		expected = expectedRow(tm, p, chk)
		diffs = append(diffs, chk.diffs...)
		cat = categoryOf(chk)
	default:
		reason, none := c.None[p]
		if !none {
			diffs = append(diffs, "the map has no row for it")
			break
		}
		if want, ok := reasonFor(p); !ok {
			diffs = append(diffs, "no rule gives this kind of file a reason")
		} else if want != reason {
			diffs = append(diffs, "its reason differs from the rule's: "+want)
		}
		if ids := m.cov.ids(p); len(ids) > 0 {
			diffs = append(diffs, "the map says it has no test, the generator gives "+strings.Join(tm.Order(ids), ", "))
		}
		expected = rowLine(rowRecord{File: p, None: reason})
	}
	g.report(p, c, files[name], expected, chk, diffs)
	return len(diffs) > 0, cat
}

// trackedTests is the test list of file p in c, and whether p has one (not a reason of no test).
func trackedTests(c *testmap.Component, p string) ([]string, bool) {
	if c == nil {
		return nil, false
	}
	ids, owned := c.Files[p]
	return ids, owned
}

// compareIDs sorts the ids of a tracked row against the ones the generator gives the path: verified where both have an
// id, a difference for an id only one of them has (unless an absent tree gives that id, which is skipped).
func compareIDs(m *mapper, generated, tracked []string) pathCheck {
	chk := pathCheck{skipped: map[string][]string{}}
	inGen, inRow := map[string]bool{}, map[string]bool{}
	for _, id := range generated {
		inGen[id] = true
	}
	for _, id := range tracked {
		inRow[id] = true
	}
	for _, id := range generated {
		if !inRow[id] {
			chk.missing = append(chk.missing, id)
			chk.diffs = append(chk.diffs, id+" is missing from the tracked row")
		}
	}
	for _, id := range tracked {
		switch tree, skip := m.unverif[id]; {
		case inGen[id]:
			chk.verified = append(chk.verified, id)
		case skip:
			chk.skipped[tree] = append(chk.skipped[tree], id)
		default:
			chk.diffs = append(chk.diffs, id+" is not produced by the generator for this path")
		}
	}
	sort.Strings(chk.verified)
	return chk
}

// skippedIDs is the ids of every tree's skip list, in one list.
func skippedIDs(skipped map[string][]string) []string {
	var out []string
	for _, tree := range treeNames(skipped) {
		out = append(out, skipped[tree]...)
	}
	return out
}

// report prints one path's verified and skipped parts, and its differences to stderr with the tracked row, the expected
// row and the first difference.
func (g *generator) report(p string, c *testmap.Component, raw []byte, expected string, chk pathCheck, diffs []string) {
	if len(chk.verified) > 0 {
		g.say("verified %s: %s", p, strings.Join(chk.verified, ", "))
	}
	for _, tree := range treeNames(chk.skipped) {
		g.say("skipped %s: %s absent, not verified: %s", p, tree, strings.Join(chk.skipped[tree], ", "))
	}
	if len(diffs) == 0 && len(chk.verified) == 0 && len(chk.skipped) == 0 {
		g.say("no test %s: the generator gives none either", p)
	}
	if len(diffs) == 0 {
		return
	}
	tracked := ""
	if c != nil {
		tracked = rawRow(raw, p)
	}
	if tracked == "" {
		tracked = "(none)"
	}
	fmt.Fprintf(g.stderr, "%s: FAIL -check -paths: %s: %s\n", tool, p, diffs[0])
	fmt.Fprintf(g.stderr, "  tracked row:  %s\n", tracked)
	fmt.Fprintf(g.stderr, "  expected row: %s (the verified part; the skipped part is not checked)\n", expected)
	for _, d := range diffs[1:] {
		fmt.Fprintf(g.stderr, "  also: %s\n", d)
	}
	g.log.Error("check paths", "path", p, "first", diffs[0])
}
