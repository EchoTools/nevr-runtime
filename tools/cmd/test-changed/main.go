// Command test-changed runs the tests that cover a branch's change, and nothing else (AGENTS.md, "Builds"):
//
//	test-changed [-repo dir] [-map dir] [-base ref] [-preset name] [-n] [-heavy]
//
// The base is the ref the change is measured from. Given -base, it is that ref. Otherwise it is the nearest candidate:
// origin/main and every local release/* branch that shares history with HEAD, the candidate whose merge-base with HEAD
// has the fewest commits up to HEAD. A tie goes to the earlier candidate, so origin/main is kept when it is among the
// nearest. A branch cut from a release branch is measured from that release; a branch cut from origin/main from origin/main.
// The change is what `git diff --name-only --no-renames -z $(git merge-base <base> HEAD)` lists: the branch's commits
// and its uncommitted edits to tracked files. --no-renames makes a file moved between two components show as a deletion
// and an addition, so both components' tests run. Each changed path is looked up in the map, the directory
// tools/test_map (schema 2, internal/testmap): the path's component, its own tests and the tests of every scanner whose
// glob matches it. The run is the union of those tests in the order testmap.Order gives, one call at a time, each printed with its exit code.
//
// Every gtest id of the run is one call of `just test-auth-unit <binary>...`, which appends one "<binary>\t<exit code>"
// line per binary it ran to the file NEVR_GTEST_RESULTS names. That file is a fresh one under
// <work root>/test-runs/test-changed/ and is kept as the run's evidence. A binary with no line gets the batch's own exit
// code (1 when the batch exited 0), and its line says the batch exited before running it.
//
// A Go test runs with `-timeout <ceiling>` (per package binary) and `-skip` for the package's shelved tests.
//
// A test the change itself removes is not planned: a pytest id whose tools/tests file the change deleted, a go id whose
// package directory it deleted, a gtest id all of whose files in the map it deleted (testmap.Removed). Each is printed
// "REMOVED <id>: <why>; not run" and recorded as a "removed" record; it is not a failure, and every other test runs. A
// deleted path that is not a test's own still plans its component's tests, from the map at the merge-base.
//
// A path that was deleted is looked up in the map at the merge-base when the map no longer has it. A changed path that no
// entry of the map covers stops the run before anything starts, naming the path; the fix is `just test-map`, never a
// hand edit of the map.
//
// Every test runs from the checkout's top directory without DISPLAY and WAYLAND_DISPLAY (a GTest under Wine must not
// reach the desktop) and with PRESET set to -preset (default $PRESET, else mingw-release), so the build and the tests
// read one build tree. -n prints the plan and runs nothing.
//
// A land runs only the fast unit tests, and testmap.Plan is the one decision about the rest (internal/testmap/skip.go). An id
// tools/test_shelf.json names is shelved: over the ceiling every test is held to, never run, `-heavy` included, and printed
// "SHELVED <id>: not run: <reason> ..."; it comes back only by being rewritten and removed from the shelf. An id
// testmap.Classify calls heavy and the shelf does not name (the Android and Quest suites by name, and any id whose fastest
// recorded run is over testmap.HeavyBound) is printed "skipped heavy <id> (<time>): <reason>"; -heavy runs it.
//
// Exit codes: 0 every test passed, or the change needs none; 1 a test failed; 2 a flag, git, the map or the results file is
// wrong; 3 a changed path is not in the map; 127 a program a test starts is not on PATH; 130 interrupted between tests;
// 74 the run log could not be written.
//
// Each run is recorded in $XDG_STATE_HOME/nevr-runtime/test-changed.jsonl (internal/runlog): invoked, plan (the base ref,
// why it was chosen and every candidate with its commit count, the merge-base, the changed paths, their components and the tests), results (the results file of a gtest batch), one test_end per test
// (its id, argv, exit and milliseconds; a gtest id also its note when the batch wrote no line for it), finished.
package main

import (
	"bytes"
	"context"
	"encoding/xml"
	"errors"
	"flag"
	"fmt"
	"io"
	"io/fs"
	"log/slog"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"syscall"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
	"github.com/EchoTools/nevr-runtime/tools/internal/testshelf"
	"github.com/EchoTools/nevr-runtime/tools/internal/treetests"
)

const (
	exitFailed      = 1
	exitUsage       = 2
	exitUncovered   = 3
	exitNotStarted  = 127
	exitInterrupted = 130
)

// execBits are the mode bits of which one makes a file a program a shell would start.
const execBits = 0o111

// dirPerm and filePerm are the modes of the results directory and file.
const (
	dirPerm  = 0o755
	filePerm = 0o644
)

// tool is the program's name: its log file and the prefix of every line it prints.
const tool = "test-changed"

// testRunsDir is the directory under the work root where the tools keep the results of test runs.
const testRunsDir = "test-runs"

// resultsEnv is the variable test-auth-unit appends its per-binary results to (justfile).
const resultsEnv = "NEVR_GTEST_RESULTS"

// runStamp is the UTC stamp a results file is named by, the same form the run log's run id uses.
const runStamp = "20060102T150405.000000Z"

// noResultFormat is the note of a gtest id whose binary the batch wrote no result for; the code is the batch's exit code.
const noResultFormat = "(no result: the batch exited %d before running it)"

// hiddenFromTests are the variables no test is started with: a GTest under Wine that sees a display takes it over.
var hiddenFromTests = []string{"DISPLAY", "WAYLAND_DISPLAY"}

func main() {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	os.Exit(run(ctx, os.Args[1:], os.Environ(), os.Stdout, os.Stderr))
}

func lookup(env []string) func(string) string {
	return func(k string) string {
		v := ""
		for _, kv := range env {
			if key, val, ok := strings.Cut(kv, "="); ok && key == k {
				v = val
			}
		}
		return v
	}
}

func run(ctx context.Context, args []string, env []string, stdout, stderr io.Writer) int {
	return runSkippingWine(wineRecipe, ctx, args, env, stdout, stderr)
}

// runSkippingWine is run with the recipe that counts as Wine-bound given: a test of the gtest batch's own machinery names
// a recipe no id uses, so its fake gtest ids run; run itself always passes wineRecipe.
func runSkippingWine(wine []string, ctx context.Context, args []string, env []string, stdout, stderr io.Writer) int {
	getenv := lookup(env)
	flags := flag.NewFlagSet(tool, flag.ContinueOnError)
	flags.SetOutput(stderr)
	repo := flags.String("repo", "", "the checkout (default: the git top level of the working directory)")
	mapFile := flags.String("map", "", "the map directory (default: <repo>/"+testmap.DefaultPath+")")
	base := flags.String("base", "", "the ref whose merge-base with HEAD the change is measured from (default: the nearest of origin/main and the local release/* branches that share history with HEAD)")
	preset := flags.String("preset", "", "the build preset: {preset} in the map and PRESET for the tests (default $PRESET, else "+testmap.DefaultPreset+")")
	dry := flags.Bool("n", false, "print the plan and run nothing")
	heavy := flags.Bool("heavy", false, "run the heavy tests too (a land runs only the fast unit tests)")
	if err := flags.Parse(args); err != nil {
		return exitUsage
	}
	if flags.NArg() > 0 {
		fmt.Fprintf(stderr, "%s: unexpected argument %q\n", tool, flags.Arg(0))
		return exitUsage
	}
	if *preset == "" {
		*preset = getenv("PRESET")
	}
	if *preset == "" {
		*preset = testmap.DefaultPreset
	}
	return runlog.Invocation(tool, args, getenv, stderr, func(log *slog.Logger) int {
		r := &runner{ctx: ctx, env: env, getenv: getenv, stdout: stdout, stderr: stderr, log: log, preset: *preset, heavy: *heavy, wine: wine}
		return r.do(*repo, *mapFile, *base, *dry)
	})
}

type runner struct {
	ctx            context.Context
	env            []string
	getenv         func(string) string
	stdout, stderr io.Writer
	log            *slog.Logger
	preset         string
	repo           string
	heavy          bool
	wine           []string // the argv prefix of a Wine-bound id (wineRecipe)
	shelf          *testshelf.Shelf
}

func (r *runner) say(format string, a ...any) { fmt.Fprintf(r.stdout, tool+": "+format+"\n", a...) }

func (r *runner) fail(code int, format string, a ...any) int {
	msg := fmt.Sprintf(format, a...)
	fmt.Fprintf(r.stderr, "%s: FAIL %s\n", tool, msg)
	r.log.Error("refused", "reason", msg, "exit", code)
	return code
}

func (r *runner) git(args ...string) (string, error) {
	cmd := exec.Command("git", args...)
	cmd.Dir, cmd.Env = r.repo, r.env
	var errb bytes.Buffer
	cmd.Stderr = &errb
	out, err := cmd.Output()
	if err != nil {
		return "", fmt.Errorf("git %s: %v: %s", strings.Join(args, " "), err, strings.TrimSpace(errb.String()))
	}
	return string(out), nil
}

// change is one changed path and what the map says about it.
type change struct {
	path, component, text string
	tests                 []string
	fromBase              bool
}

// step is one call of the run: one test id, or the batch of every gtest id, which one call of test-auth-unit runs, or
// the batch of every pytest id, which one call of tools/run_tool_tests.py runs (the files it names, one JUnit record each).
type step struct {
	ids    []string
	argv   []string
	batch  bool
	pytest bool
}

// outcome is the exit of one test id, and the note the run gives it when it has no result of its own.
type outcome struct {
	id   string
	code int
	note string
}

func (r *runner) do(repo, mapFile, base string, dry bool) int {
	r.repo = repo
	if r.repo == "" {
		top, err := r.git("rev-parse", "--show-toplevel")
		if err != nil {
			return r.fail(exitUsage, "%v", err)
		}
		r.repo = strings.TrimSpace(top)
	}
	if mapFile == "" {
		mapFile = filepath.Join(r.repo, testmap.DefaultPath)
	}
	m, err := testmap.Load(mapFile)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	if r.shelf, err = testshelf.Load(filepath.Join(r.repo, testshelf.DefaultPath)); err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	choice, err := r.resolveBase(base)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	mb := choice.mb
	diff, err := r.git("diff", "--name-only", "--no-renames", "-z", mb)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	var paths []string
	for _, p := range strings.Split(diff, "\x00") {
		if p != "" {
			paths = append(paths, p)
		}
	}
	r.say("base %s (git merge-base %s HEAD; %s); %d changed path(s)", mb, choice.ref, choice.reason, len(paths))
	if len(paths) == 0 {
		r.log.Info("plan", choice.logFields(mb, paths, []string{})...)
		r.say("no path differs from the merge-base: nothing to run")
		return 0
	}
	var baseMap *testmap.Map
	var baseMapErr error
	loadBase := func() (*testmap.Map, error) {
		if baseMap == nil && baseMapErr == nil {
			baseMap, baseMapErr = r.mapAt(mb, filepath.ToSlash(relTo(r.repo, mapFile)))
		}
		return baseMap, baseMapErr
	}
	var changes []change
	var uncovered []string
	deleted := map[string]bool{}
	// The tests discovery gives a path come from the tree, read once per run (#2881). treeComponent names the component of
	// a path the committed map has no row for.
	const treeComponent = "(tree)"
	var disc treetests.Coverage
	discovered := func() (treetests.Coverage, error) {
		if disc == nil {
			c, err := treetests.Discover(r.repo)
			if err != nil {
				return nil, err
			}
			disc = c
		}
		return disc, nil
	}
	// A deleted file in discovery's scope is covered as it was at the merge-base, read once per run from an export of that tree.
	var atBase treetests.Coverage
	discoveredAtBase := func() (treetests.Coverage, error) {
		if atBase != nil {
			return atBase, nil
		}
		dir, err := r.scratchDir("base-tree-")
		if err != nil {
			return nil, err
		}
		defer os.RemoveAll(dir)
		c, err := treetests.DiscoverAt(r.repo, mb, dir)
		if err != nil {
			return nil, err
		}
		atBase = c
		return atBase, nil
	}
	// noTests is the change for a path in discovery's scope that has no test of its own: its kind has a reason (treetests.ReasonFor)
	// and the tree gave it none, so what covers it is the scanners that read it, if any.
	noTests := func(p string) (change, bool) {
		why, has := treetests.ReasonFor(p)
		if !has {
			return change{}, false
		}
		text, tests := "no tests of its own: "+why, []string(nil)
		if names, scanned := m.ScannersOf(p); len(names) > 0 {
			text += " ; scanners " + strings.Join(names, ", ") + ": " + strings.Join(scanned, " ")
			tests = scanned
		}
		return change{path: p, component: treeComponent, text: text, tests: tests}, true
	}
	for _, p := range paths {
		gone := false
		if _, statErr := os.Stat(filepath.Join(r.repo, p)); errors.Is(statErr, fs.ErrNotExist) {
			gone = true
			deleted[p] = true
		}
		lk, ok := m.Lookup(p)
		fromBase := false
		if !ok {
			if gone {
				if bm, err := loadBase(); err == nil {
					lk, ok = bm.Lookup(p)
					fromBase = ok
				}
			}
		}
		if gone && treetests.Scope(p) {
			// The rule for a deleted path in discovery's scope (#2881): it selects at least what it selected at the merge-base,
			// whether the map has a row for it there or the tree is its map. The union is the base map's row (when there is
			// one), what discovery gives the path in the tree at the merge-base, and the scanners that match it.
			base, err := discoveredAtBase()
			if err != nil {
				return r.fail(exitUsage, "discovering the tests of the tree at the merge-base: %v", err)
			}
			found := base[p]
			names, scanned := m.ScannersOf(p)
			if ok || len(found) > 0 {
				tests := append([]string(nil), found...)
				text := "not in the map: discovered from the tree at the merge-base"
				component := treeComponent
				if ok {
					tests = append(append([]string(nil), lk.Tests...), found...)
					text = describe(lk) + " + discovered from the tree at the merge-base"
					component = lk.Component.Name
				} else if len(names) > 0 {
					text += " ; scanners " + strings.Join(names, ", ") + ": " + strings.Join(scanned, " ")
					tests = append(tests, scanned...)
				}
				changes = append(changes, change{path: p, component: component, text: text, tests: tests, fromBase: fromBase})
				continue
			}
			if c, covered := noTests(p); covered && !ok {
				c.text += " (deleted: looked up in the tree at the merge-base)"
				changes = append(changes, c)
				continue
			}
		}
		if !gone && treetests.Scope(p) {
			cov, err := discovered()
			if err != nil {
				return r.fail(exitUsage, "discovering the tests from the tree: %v", err)
			}
			if found := cov[p]; len(found) > 0 {
				switch {
				case treetests.RootDocument(p):
					// The documentation checks, and the scanners that read the file (the map's, here, and the tests that walk the
					// tree, below): a change to an ADR still runs the test that walks docs/adr.
					text, tests, component := "a root documentation file: the documentation checks (discovered from the tree)", found, treeComponent
					if ok {
						// The row the map still holds for it (its own tests and its scanners) is joined, never dropped.
						text += " + " + describe(lk)
						tests = append(append([]string(nil), lk.Tests...), found...)
						component = lk.Component.Name
					} else if names, scanned := m.ScannersOf(p); len(names) > 0 {
						text += " ; scanners " + strings.Join(names, ", ") + ": " + strings.Join(scanned, " ")
						tests = append(append([]string(nil), found...), scanned...)
					}
					changes = append(changes, change{path: p, component: component, text: text, tests: tests})
					continue
				case ok:
					changes = append(changes, change{path: p, component: lk.Component.Name, text: describe(lk) + " + discovered from the tree", tests: append(append([]string(nil), lk.Tests...), found...), fromBase: fromBase})
					continue
				default:
					text, tests := "not in the map: discovered from the tree", found
					// A scanner reads the file wherever it lives, so a missing row does not drop its tests.
					if names, scanned := m.ScannersOf(p); len(names) > 0 {
						text += " ; scanners " + strings.Join(names, ", ") + ": " + strings.Join(scanned, " ")
						tests = append(append([]string(nil), found...), scanned...)
					}
					changes = append(changes, change{path: p, component: treeComponent, text: text, tests: tests})
					continue
				}
			}
			if c, covered := noTests(p); covered && !ok {
				changes = append(changes, c)
				continue
			}
		}
		if !ok {
			uncovered = append(uncovered, p)
			continue
		}
		changes = append(changes, change{path: p, component: lk.Component.Name, text: describe(lk), tests: lk.Tests, fromBase: fromBase})
	}
	if len(uncovered) > 0 {
		for _, p := range uncovered {
			fmt.Fprintf(r.stderr, "%s: FAIL %s is not in %s: run just test-map and commit the map it writes\n", tool, p, relTo(r.repo, mapFile))
		}
		r.log.Error("uncovered", "merge_base", mb, "paths", uncovered, "exit", exitUncovered)
		fmt.Fprintf(r.stderr, "%s: FAIL %d changed path(s) not in the map; nothing was run\n", tool, len(uncovered))
		return exitUncovered
	}
	// A pytest test that walks the tree reads files its text never names. The committed map carries the walks it was written
	// with (its scanners); the walks of the tree as it is come from its own text (#2881), so a test added since the map was
	// written is selected for the files it walks.
	if len(changes) > 0 {
		walks, err := treetests.DiscoverWalkScanners(r.repo)
		if err != nil {
			return r.fail(exitUsage, "discovering the walks of the tests from the tree: %v", err)
		}
		for i := range changes {
			c := &changes[i]
			var names, added []string
			for _, w := range walks {
				if !matchesAny(w.Globs, c.path) {
					continue
				}
				for _, id := range w.Tests {
					if !slices.Contains(c.tests, id) {
						c.tests = append(c.tests, id)
						added = append(added, id)
						names = append(names, w.Name)
					}
				}
			}
			if len(added) > 0 {
				c.text += " ; discovered walks " + strings.Join(names, ", ") + ": " + strings.Join(added, " ")
			}
		}
	}
	var all []string
	var components []string
	for _, c := range changes {
		line := fmt.Sprintf("%s -> %s : %s", c.path, c.component, c.text)
		if c.fromBase {
			line += " (deleted: looked up in the map at the merge-base)"
		}
		r.say("%s", line)
		components = append(components, c.component)
		all = append(all, c.tests...)
	}
	ordered, removed := r.dropRemoved(m.Order(all), testmap.Deletion{Paths: deleted, HasGo: r.hasGo}, m, loadBase)
	selected, skipped, err := testmap.Plan(r.shelf, ordered, r.heavy)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	selected, wine, err := r.splitWine(m, selected)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	skipped = append(skipped, wine...)
	for _, k := range skipped {
		r.sayskip(k)
	}
	steps, err := r.plan(m, selected)
	if err != nil {
		return r.fail(exitUsage, "%v", err)
	}
	var ids []string
	for _, st := range steps {
		ids = append(ids, st.ids...)
	}
	r.log.Info("plan", append(choice.logFields(mb, paths, ids), "components", components, "preset", r.preset)...)
	if len(ids) == 0 {
		if len(skipped) > 0 || removed > 0 {
			r.say("no tests to run: every test of the change is removed, shelved or heavy (listed above)")
		} else {
			r.say("no tests to run: no changed path's component has any")
		}
		return 0
	}
	r.say("%d test(s), in this order: %s", len(ids), strings.Join(ids, " "))
	if dry {
		r.say("-n: nothing run")
		return 0
	}
	results := ""
	for _, st := range steps {
		if st.batch {
			if results, err = r.newResultsFile(); err != nil {
				return r.fail(exitUsage, "%v", err)
			}
			r.log.Info("results", "file", results)
			break
		}
	}
	return r.runSteps(steps, results)
}

// hasGo reports whether the repository-relative directory holds a Go source file in the checkout.
func (r *runner) hasGo(rel string) bool {
	entries, err := os.ReadDir(filepath.Join(r.repo, rel))
	if err != nil {
		return false
	}
	for _, e := range entries {
		if !e.IsDir() && strings.HasSuffix(e.Name(), ".go") {
			return true
		}
	}
	return false
}

// dropRemoved takes out of ids every test the change itself removed (testmap.Removed), printing one "REMOVED" line for
// each and recording it in the run log. A removed id is not run and is not a failure. The base map is read, for a gtest
// id's files, only when there is a gtest id and a deletion. It returns the ids left and how many it dropped.
func (r *runner) dropRemoved(ids []string, del testmap.Deletion, m *testmap.Map, loadBase func() (*testmap.Map, error)) ([]string, int) {
	if len(del.Paths) == 0 {
		return ids, 0
	}
	maps := []*testmap.Map{m}
	if bm, err := loadBase(); err == nil {
		maps = append(maps, bm)
	}
	var kept []string
	dropped := 0
	for _, id := range ids {
		why, gone := testmap.Removed(id, del, maps...)
		if !gone {
			kept = append(kept, id)
			continue
		}
		dropped++
		r.say("REMOVED %s: %s; not run", id, why)
		r.log.Info("removed", "test", id, "reason", why)
	}
	return kept, dropped
}

// The refs a default base is chosen from: origin/main, and the local release branches (AGENTS.md, "Builds").
const (
	mainRef          = "refs/remotes/origin/main"
	headsPrefix      = "refs/heads/"
	releaseRefPrefix = "refs/heads/release/"
	remotesPrefix    = "refs/remotes/"
)

// candidate is one ref a base may be: its merge-base with HEAD, and the commits from that merge-base up to HEAD.
type candidate struct {
	ref, mb string
	past    int
}

// baseChoice is the base the change is measured from, why it was chosen, and every candidate the choice weighed.
type baseChoice struct {
	candidate
	reason     string
	candidates []candidate
}

// logFields are the plan record's fields for this choice, the tests and paths of the run being the caller's.
func (c baseChoice) logFields(mb string, paths, tests []string) []any {
	list := make([]string, 0, len(c.candidates))
	for _, k := range c.candidates {
		list = append(list, fmt.Sprintf("%s=%d", k.ref, k.past))
	}
	return []any{"base_ref", c.ref, "base_reason", c.reason, "candidates", list, "merge_base", mb, "paths", paths, "tests", tests}
}

// shortRef is a ref as the run prints it: refs/remotes/origin/main is origin/main, refs/heads/release/x is release/x.
func shortRef(full string) string {
	if s, ok := strings.CutPrefix(full, remotesPrefix); ok {
		return s
	}
	return strings.TrimPrefix(full, headsPrefix)
}

// mergeBase is the merge-base of rev and HEAD. It is an error when they share no history, or rev is not in the clone.
func (r *runner) mergeBase(rev string) (string, error) {
	out, err := r.git("merge-base", rev, "HEAD")
	if err != nil {
		return "", err
	}
	return strings.TrimSpace(out), nil
}

// commitsUpTo is how many commits lie between mb and HEAD.
func (r *runner) commitsUpTo(mb string) (int, error) {
	out, err := r.git("rev-list", "--count", mb+"..HEAD")
	if err != nil {
		return 0, err
	}
	n, err := strconv.Atoi(strings.TrimSpace(out))
	if err != nil {
		return 0, fmt.Errorf("git rev-list --count %s..HEAD: %w", mb, err)
	}
	return n, nil
}

// candidateRefs lists the full names of the refs a default base is chosen from: origin/main first, then the local release
// branches in name order, so a tie in the choice goes to origin/main.
func (r *runner) candidateRefs() ([]string, error) {
	out, err := r.git("for-each-ref", "--format=%(refname)", headsPrefix)
	if err != nil {
		return nil, err
	}
	refs := []string{mainRef}
	for _, full := range strings.Split(out, "\n") {
		if strings.HasPrefix(full, releaseRefPrefix) {
			refs = append(refs, full)
		}
	}
	return refs, nil
}

// resolveBase is the base the change is measured from: the ref given with -base, else the nearest candidate that shares
// history with HEAD, the one with the fewest commits from its merge-base up to HEAD (a tie: the first of them).
func (r *runner) resolveBase(given string) (baseChoice, error) {
	if given != "" {
		mb, err := r.mergeBase(given)
		if err != nil {
			return baseChoice{}, fmt.Errorf("%v (is %s fetched? git fetch origin main)", err, given)
		}
		past, err := r.commitsUpTo(mb)
		if err != nil {
			return baseChoice{}, err
		}
		c := candidate{ref: given, mb: mb, past: past}
		return baseChoice{candidate: c, reason: "given by -base", candidates: []candidate{c}}, nil
	}
	refs, err := r.candidateRefs()
	if err != nil {
		return baseChoice{}, err
	}
	var cands []candidate
	var tried []string
	for _, full := range refs {
		tried = append(tried, shortRef(full))
		mb, err := r.mergeBase(full)
		if err != nil {
			continue // no history shared with HEAD, or the ref is not in this clone
		}
		past, err := r.commitsUpTo(mb)
		if err != nil {
			return baseChoice{}, err
		}
		cands = append(cands, candidate{ref: shortRef(full), mb: mb, past: past})
	}
	if len(cands) == 0 {
		return baseChoice{}, fmt.Errorf("no candidate base shares history with HEAD: tried %s (name one with -base)", strings.Join(tried, ", "))
	}
	best := cands[0]
	for _, c := range cands[1:] {
		if c.past < best.past {
			best = c
		}
	}
	return baseChoice{candidate: best, reason: chooseReason(best, cands), candidates: cands}, nil
}

// chooseReason says, for the base line and the run log, why best was chosen from cands.
func chooseReason(best candidate, cands []candidate) string {
	var list []string
	var tied []string
	for _, c := range cands {
		list = append(list, fmt.Sprintf("%s=%d", c.ref, c.past))
		if c.past == best.past {
			tied = append(tied, c.ref)
		}
	}
	switch {
	case len(cands) == 1:
		return "the only candidate that shares history with HEAD"
	case len(tied) > 1:
		return fmt.Sprintf("tie at %d commit(s) between %s: %s, the first of them, is kept", best.past, strings.Join(tied, ", "), best.ref)
	default:
		return fmt.Sprintf("the nearest by commits up to HEAD among %s: %s", strings.Join(list, ", "), best.ref)
	}
}

// mapAt reads the map directory dir (repository-relative) as the commit rev has it.
func (r *runner) mapAt(rev, dir string) (*testmap.Map, error) {
	list, err := r.git("ls-tree", "-r", "--name-only", "-z", rev, "--", dir+"/")
	if err != nil {
		return nil, err
	}
	files := map[string][]byte{}
	for _, p := range strings.Split(list, "\x00") {
		if p == "" {
			continue
		}
		data, err := r.git("show", rev+":"+p)
		if err != nil {
			return nil, err
		}
		files[strings.TrimPrefix(p, dir+"/")] = []byte(data)
	}
	return testmap.ParseFiles(files)
}

// measuredText is a heavy id's fastest recorded run for the "skipped heavy" line.
func measuredText(ms int64) string {
	if ms <= 0 {
		return "no run time kept"
	}
	return fmt.Sprintf("fastest run %.0f s", float64(ms)/millisPerSecond)
}

// millisPerSecond converts the run log's milliseconds to the seconds the line prints.
const millisPerSecond = 1000

// wineRecipe is the recipe a gtest id runs through unless the map's targets give it another command. It loads Wine and
// refuses every run (justfile _wine-shelved, owner direction 2026-11-29: no agent runs a test that loads Wine).
var wineRecipe = []string{"just", "test-auth-unit"}

// wineShelvedReason is what a Wine-bound id is skipped with. Its Skip has no Date: it is not an entry of
// tools/test_shelf.json, so sayskip names no shelf file and no way back through the shelf.
const wineShelvedReason = "loads Wine, and the recipe it runs through (justfile _wine-shelved) refuses every run"

// splitWine moves every id whose command is the Wine recipe out of the ids to run and into skips of kind shelved, whether
// or not the shelf file lists it: a test added after the shelf was written is skipped as the others are, and the land gate
// never starts Wine and never fails on it. An id the map's targets give a native command stays.
func (r *runner) splitWine(m *testmap.Map, ids []string) (keep []string, skips []testmap.Skip, err error) {
	for _, id := range ids {
		argv, err := m.Command(id, r.preset)
		if err != nil {
			return nil, nil, err
		}
		if len(argv) > len(r.wine) && sameStrings(argv[:len(r.wine)], r.wine) {
			skips = append(skips, testmap.Skip{ID: id, Kind: testmap.SkipShelved, Reason: wineShelvedReason})
			continue
		}
		keep = append(keep, id)
	}
	return keep, skips, nil
}

// sayskip prints, and records in the run log, one line for an id the run does not start: which kind skipped it (shelved or
// heavy) and why. A shelved id is never run, so its line says what brings it back; a heavy id is run by -heavy.
func (r *runner) sayskip(k testmap.Skip) {
	if k.Kind == testmap.SkipShelved && k.Date == "" {
		r.say("SHELVED %s: not run: %s; it runs only as a system test or natively, -heavy does not run it", k.ID, k.Reason)
		r.log.Info("shelved", "test", k.ID, "reason", k.Reason)
		return
	}
	if k.Kind == testmap.SkipShelved {
		r.say("SHELVED %s: not run: %s (shelved %s; %s); it comes back only by being rewritten to run under the ceiling and removed from the shelf, -heavy does not run it", k.ID, k.Reason, k.Date, testshelf.DefaultPath)
		r.log.Info("shelved", "test", k.ID, "date", k.Date, "reason", k.Reason)
		return
	}
	r.say("skipped heavy %s (%s): %s; run test-changed -heavy for it", k.ID, measuredText(k.Millis), k.Reason)
	r.log.Info("skipped_heavy", "test", k.ID, "rule", k.Rule, "fastest_ms", k.Millis, "reason", k.Reason)
}

// withGoCeiling is a Go test's argv held to the ceiling and without the shelf's tests of that package: `-timeout` bounds the
// package's whole test binary (the go tool has no per-test timeout), so every test in it is held to the ceiling, and -skip
// keeps the package's shelved tests out.
func (r *runner) withGoCeiling(argv []string, pkg string) []string {
	at := -1
	for i, a := range argv {
		if a == "test" {
			at = i
			break
		}
	}
	if at < 0 {
		return argv
	}
	add := []string{"-timeout", r.shelf.CeilingArg()}
	if skip := r.shelf.GoSkip(pkg); skip != "" {
		add = append(add, "-skip", skip)
	}
	out := append([]string(nil), argv[:at+1]...)
	out = append(out, argv[at+1:len(argv)-1]...)
	out = append(out, add...)
	return append(out, argv[len(argv)-1])
}

// describe is what the map says about one path, for the plan's line.
func describe(lk testmap.Lookup) string {
	own := "no tests of its own: " + lk.None
	if len(lk.Own) > 0 {
		own = strings.Join(lk.Own, " ")
	}
	if len(lk.Scanners) == 0 {
		return own
	}
	mine := map[string]bool{}
	for _, id := range lk.Own {
		mine[id] = true
	}
	var extra []string
	for _, id := range lk.Tests {
		if !mine[id] {
			extra = append(extra, id)
		}
	}
	scanned := strings.Join(extra, " ")
	if len(extra) == 0 {
		scanned = "no new tests"
	}
	return fmt.Sprintf("%s ; scanners %s: %s", own, strings.Join(lk.Scanners, ", "), scanned)
}

// plan turns the ordered ids into the calls of the run. The gtest ids become one step, in the place of the first of them,
// whose argv is the command of the first with every other id's binary appended.
func (r *runner) plan(m *testmap.Map, ids []string) ([]step, error) {
	var steps []step
	var batch step
	var prefix, names []string
	batchAt := -1
	var pyPrefix, pyNames, pyIDs []string
	pyAt := -1
	for _, id := range ids {
		argv, err := m.Command(id, r.preset)
		if err != nil {
			return nil, err
		}
		if len(argv) == 0 {
			return nil, fmt.Errorf("test %s has no command", id)
		}
		kind, _, _ := strings.Cut(id, ":")
		if kind == testmap.KindGo {
			argv = r.withGoCeiling(argv, strings.TrimPrefix(id, testmap.KindGo+":"))
		}
		if kind == testmap.KindPytest {
			p := argv[:len(argv)-1]
			if pyAt < 0 {
				pyAt = len(steps)
				steps = append(steps, step{})
				pyPrefix = append([]string(nil), p...)
			} else if !sameStrings(p, pyPrefix) {
				return nil, fmt.Errorf("pytest test %s runs as %v, not as the other pytest tests' %v", id, argv, pyPrefix)
			}
			pyNames = append(pyNames, argv[len(argv)-1])
			pyIDs = append(pyIDs, id)
			continue
		}
		if kind != testmap.KindGTest {
			steps = append(steps, step{ids: []string{id}, argv: argv})
			continue
		}
		p := argv[:len(argv)-1]
		if batchAt < 0 {
			batchAt = len(steps)
			steps = append(steps, step{})
			prefix = append([]string(nil), p...)
		} else if !sameStrings(p, prefix) {
			return nil, fmt.Errorf("gtest test %s runs as %v, not as the other gtest tests' %v", id, argv, prefix)
		}
		names = append(names, argv[len(argv)-1])
		batch.ids = append(batch.ids, id)
	}
	if batchAt >= 0 {
		batch.argv = append(append([]string(nil), prefix...), names...)
		batch.batch = true
		steps[batchAt] = batch
	}
	if pyAt >= 0 {
		steps[pyAt] = step{ids: pyIDs, argv: append(append([]string(nil), pyPrefix...), pyNames...), batch: true, pytest: true}
	}
	return steps, nil
}

// runSteps runs the steps in order, stopping between them on an interrupt, and summarises the run.
func (r *runner) runSteps(steps []step, results string) int {
	childEnv := r.childEnv()
	total := 0
	for _, st := range steps {
		total += len(st.ids)
	}
	var failed []string
	done := 0
	for _, st := range steps {
		if r.ctx.Err() != nil {
			r.log.Warn("interrupted", "before", st.ids[0], "exit", exitInterrupted)
			fmt.Fprintf(r.stderr, "%s: interrupted before %s; %d test(s) not run\n", tool, st.ids[0], total-done)
			return exitInterrupted
		}
		var outs []outcome
		if st.batch {
			if st.pytest {
				outs = r.runPytest(st, childEnv)
			} else {
				outs = r.runBatch(st, results, childEnv)
			}
		} else {
			outs = []outcome{r.runOne(st, childEnv)}
		}
		for _, o := range outs {
			if o.code != 0 {
				failed = append(failed, fmt.Sprintf("%s (exit %d)", o.id, o.code))
			}
		}
		done += len(st.ids)
	}
	if len(failed) > 0 {
		r.say("%d test(s): %d passed, %d failed: %s", total, total-len(failed), len(failed), strings.Join(failed, ", "))
		return exitFailed
	}
	r.say("%d test(s): all passed", total)
	return 0
}

// runOne runs one test id as its own call.
func (r *runner) runOne(st step, env []string) outcome {
	id := st.ids[0]
	r.say("run %s: %s", id, strings.Join(st.argv, " "))
	started := time.Now()
	code := r.start(st.argv, env)
	ms := time.Since(started).Milliseconds()
	r.log.Info("test_end", "test", id, "argv", st.argv, "exit", code, "ms", ms)
	r.say("%s exit %d (%.1f s)", id, code, time.Since(started).Seconds())
	return outcome{id: id, code: code}
}

// runBatch runs the gtest batch as one call, with NEVR_GTEST_RESULTS naming the results file, then reads each id's own
// result from it. An id with no line gets the batch's exit code, or 1 when the batch exited 0.
func (r *runner) runBatch(st step, results string, env []string) []outcome {
	r.say("run %s: %s", strings.Join(st.ids, " "), strings.Join(st.argv, " "))
	started := time.Now()
	code := r.start(st.argv, withEnv(env, resultsEnv+"="+results))
	ms := time.Since(started).Milliseconds()
	got, err := readResults(results)
	if err != nil {
		r.log.Error("results_unreadable", "file", results, "error", err.Error())
		fmt.Fprintf(r.stderr, "%s: FAIL %v\n", tool, err)
	}
	outs := make([]outcome, 0, len(st.ids))
	for _, id := range st.ids {
		_, name, _ := strings.Cut(id, ":")
		o := outcome{id: id}
		if c, ok := got[name]; ok {
			o.code = c
		} else {
			o.code = code
			if o.code == 0 {
				o.code = exitFailed
			}
			o.note = fmt.Sprintf(noResultFormat, code)
		}
		args := []any{"test", id, "argv", st.argv, "exit", o.code, "ms", ms}
		line := fmt.Sprintf("%s exit %d", id, o.code)
		if o.note != "" {
			args = append(args, "note", o.note)
			line += " " + o.note
		}
		r.log.Info("test_end", args...)
		r.say("%s", line)
		outs = append(outs, o)
	}
	return outs
}

// readResults reads the "<binary>\t<exit code>" lines a test-auth-unit call appended. A line that is not one is an error,
// and the lines before it are returned with it.
func readResults(file string) (map[string]int, error) {
	data, err := os.ReadFile(file)
	if err != nil {
		return nil, err
	}
	got := map[string]int{}
	for n, row := range strings.Split(string(data), "\n") {
		if row == "" {
			continue
		}
		name, code, ok := strings.Cut(row, "\t")
		c, cerr := strconv.Atoi(code)
		if !ok || cerr != nil || name == "" {
			return got, fmt.Errorf("results file %s line %d is not <binary>, a tab and an exit code: %q", file, n+1, row)
		}
		got[name] = c
	}
	return got, nil
}

// newResultsFile makes the fresh, empty results file of a gtest batch, under the work root, and returns its path.
func (r *runner) newResultsFile() (string, error) {
	workRoot, err := runroot.WorkRoot(r.getenv)
	if err != nil {
		return "", fmt.Errorf("work root: %w", err)
	}
	dir := filepath.Join(workRoot, testRunsDir, tool)
	if err := os.MkdirAll(dir, dirPerm); err != nil {
		return "", fmt.Errorf("results directory: %w", err)
	}
	name := fmt.Sprintf("%s-%d.tsv", time.Now().UTC().Format(runStamp), os.Getpid())
	path := filepath.Join(dir, name)
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, filePerm)
	if err != nil {
		return "", fmt.Errorf("results file: %w", err)
	}
	return path, f.Close()
}

// childEnv is the environment every test starts with: this one, without the display variables, without the results
// variable (only the gtest batch gets one), with PRESET.
func (r *runner) childEnv() []string {
	var out []string
	for _, kv := range r.env {
		key, _, _ := strings.Cut(kv, "=")
		hidden := key == "PRESET" || key == resultsEnv
		for _, h := range hiddenFromTests {
			hidden = hidden || key == h
		}
		if !hidden {
			out = append(out, kv)
		}
	}
	return append(out, "PRESET="+r.preset)
}

// start runs argv in the checkout and returns its exit code; a program that cannot be started is 127, as a shell has it.
func (r *runner) start(argv []string, env []string) int {
	return r.startTo(argv, env, r.stdout)
}

// startTo runs argv as start does, with its standard output written to stdout (the pytest batch reads the XML path from it).
func (r *runner) startTo(argv []string, env []string, stdout io.Writer) int {
	prog, err := findProgram(argv[0], lookup(env)("PATH"))
	if err != nil {
		fmt.Fprintf(r.stderr, "%s: cannot start %s: %v\n", tool, argv[0], err)
		return exitNotStarted
	}
	cmd := exec.Command(prog, argv[1:]...)
	cmd.Args[0] = argv[0]
	cmd.Dir, cmd.Env = r.repo, env
	cmd.Stdout, cmd.Stderr = stdout, r.stderr
	err = cmd.Run()
	var exitErr *exec.ExitError
	switch {
	case err == nil:
		return 0
	case errors.As(err, &exitErr):
		if code := exitErr.ExitCode(); code >= 0 {
			return code
		}
		fmt.Fprintf(r.stderr, "%s: %s ended by a signal: %v\n", tool, argv[0], err)
		return exitFailed
	default:
		fmt.Fprintf(r.stderr, "%s: cannot start %s: %v\n", tool, argv[0], err)
		return exitNotStarted
	}
}

// pytestXML is the line run_tool_tests.py prints with the path of the JUnit XML it wrote for the run.
var pytestXML = regexp.MustCompile(`generated xml file: (\S+)`)

// junitNode is one element of a JUnit XML; Children are the elements it holds, Failure and Error are set when it has one.
type junitNode struct {
	XMLName   xml.Name
	Classname string      `xml:"classname,attr"`
	Time      string      `xml:"time,attr"`
	Failure   *struct{}   `xml:"failure"`
	Error     *struct{}   `xml:"error"`
	Children  []junitNode `xml:",any"`
}

// junitResult is one planned file's result read from the JUnit XML.
type junitResult struct {
	tests   int
	failed  bool
	seconds float64
}

// junitCases appends every testcase element under n, in document order.
func junitCases(n junitNode, out *[]junitNode) {
	if n.XMLName.Local == "testcase" {
		*out = append(*out, n)
	}
	for _, c := range n.Children {
		junitCases(c, out)
	}
}

// junitResults gives each name the testcases of the file it names. A testcase belongs to a name when one dot-separated
// part of its classname is that name: pytest names the class by the dotted module path, then the class.
func junitResults(data []byte, names []string) (map[string]junitResult, error) {
	var doc junitNode
	if err := xml.Unmarshal(data, &doc); err != nil {
		return nil, err
	}
	var cases []junitNode
	junitCases(doc, &cases)
	res := map[string]junitResult{}
	for _, c := range cases {
		parts := strings.Split(c.Classname, ".")
		for _, name := range names {
			if !slices.Contains(parts, name) {
				continue
			}
			r := res[name]
			r.tests++
			r.failed = r.failed || c.Failure != nil || c.Error != nil
			if t, err := strconv.ParseFloat(c.Time, 64); err == nil {
				r.seconds += t
			}
			res[name] = r
		}
	}
	return res, nil
}

// runPytest runs the pytest batch as one call of run_tool_tests.py, then gives each planned file its own record from the
// JUnit XML that call wrote: its result and its time. A file the XML does not show keeps the call's exit code, with a note.
func (r *runner) runPytest(st step, env []string) []outcome {
	r.say("run %s: %s", strings.Join(st.ids, " "), strings.Join(st.argv, " "))
	var stdout bytes.Buffer
	started := time.Now()
	code := r.startTo(st.argv, env, io.MultiWriter(r.stdout, &stdout))
	ms := time.Since(started).Milliseconds()
	names := make([]string, 0, len(st.ids))
	for _, id := range st.ids {
		_, name, _ := strings.Cut(id, ":")
		names = append(names, name)
	}
	var results map[string]junitResult
	note := ""
	if m := pytestXML.FindStringSubmatch(stdout.String()); m == nil {
		note = "no JUnit XML path in the output of the call"
	} else if data, err := os.ReadFile(m[1]); err != nil {
		note = fmt.Sprintf("JUnit XML unreadable: %v", err)
	} else if results, err = junitResults(data, names); err != nil {
		note = fmt.Sprintf("JUnit XML unparsable: %v", err)
	}
	outs := make([]outcome, 0, len(st.ids))
	for _, id := range st.ids {
		_, name, _ := strings.Cut(id, ":")
		o := outcome{id: id, code: code}
		idMs := ms
		if note != "" {
			o.note = note
		} else if res, ok := results[name]; ok {
			idMs = int64(res.seconds * 1000)
			o.code = 0
			if res.failed {
				o.code = exitFailed
			}
		} else {
			o.note = "no testcase for this file in the JUnit XML"
		}
		args := []any{"test", id, "argv", st.argv, "exit", o.code, "ms", idMs}
		line := fmt.Sprintf("%s exit %d", id, o.code)
		if o.note != "" {
			args = append(args, "note", o.note)
			line += " " + o.note
		}
		r.log.Info("test_end", args...)
		r.say("%s", line)
		outs = append(outs, o)
	}
	return outs
}

// findProgram resolves name on path (the tests' PATH, not this process's), as a shell does.
func findProgram(name, path string) (string, error) {
	if strings.Contains(name, "/") {
		return name, nil
	}
	for _, dir := range filepath.SplitList(path) {
		if dir == "" {
			continue
		}
		cand := filepath.Join(dir, name)
		if st, err := os.Stat(cand); err == nil && !st.IsDir() && st.Mode()&execBits != 0 {
			return cand, nil
		}
	}
	return "", fmt.Errorf("%s is not on PATH", name)
}

// withEnv is env with kv added at the end (a later KEY=VALUE of the same key wins in a child process).
func withEnv(env []string, kv string) []string {
	return append(append([]string(nil), env...), kv)
}

// sameStrings reports whether a and b hold the same strings in the same order.
func sameStrings(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

func relTo(root, file string) string {
	if rel, err := filepath.Rel(root, file); err == nil && !strings.HasPrefix(rel, "..") {
		return rel
	}
	return file
}

// matchesAny reports whether file matches one of globs.
func matchesAny(globs []string, file string) bool {
	for _, g := range globs {
		if testmap.MatchGlob(g, file) {
			return true
		}
	}
	return false
}

// scratchDir makes a fresh directory, below the work root, for a tree the run exports; the caller removes it.
func (r *runner) scratchDir(prefix string) (string, error) {
	workRoot, err := runroot.WorkRoot(r.getenv)
	if err != nil {
		return "", fmt.Errorf("work root: %w", err)
	}
	dir := filepath.Join(workRoot, testRunsDir, tool)
	if err := os.MkdirAll(dir, dirPerm); err != nil {
		return "", fmt.Errorf("scratch directory: %w", err)
	}
	return os.MkdirTemp(dir, prefix)
}
