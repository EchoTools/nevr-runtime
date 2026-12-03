package main

import (
	"fmt"
	"path"
	"regexp"
	"sort"
	"strings"

	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
	"github.com/EchoTools/nevr-runtime/tools/internal/treetests"
)

// walkScannerPrefix starts the name of each scanner this file derives.
const walkScannerPrefix = treetests.WalkScannerPrefix

// goWalkRe finds a Go walk of a tree: filepath.Walk, fs.WalkDir or `ls-files`.
var goWalkRe = regexp.MustCompile(`filepath\.Walk(Dir)?\(|fs\.WalkDir\(|"ls-files"`)

// sortedKeys is the keys of set in sorted order.
func sortedKeys(set map[string]bool) []string {
	var out []string
	for k := range set {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

// walkScanner is the scanner of one test: its id and the globs it reads.
func walkScanner(stem, id string, globs []string) testmap.Scanner {
	return testmap.Scanner{Name: walkScannerPrefix + stem, Globs: globs, Tests: []string{id}}
}

// goWalk is what a Go package that walks the tree reads: the globs of the repository files, or why it reads none.
type goWalk struct {
	globs   []string
	scanner string // the name of a scanner in rules.go that already selects the package
	why     string
}

// goWalks declares each package under tools/ whose Go text walks a tree. A package with a walk call that is not here fails
// the generator: whether the walk reads the repository, and which files, is a decision a person makes here.
var goWalks = map[string]goWalk{
	"cmd/one-home": {scanner: "one-home", why: "reads every tracked Markdown file"},
	"cmd/comment-cites-commit": {globs: []string{"src/**/*.h", "src/**/*.hpp", "src/**/*.cpp", "src/**/*.cc", "src/**/*.c", "src/**/*.inc", "src/**/*.inl", "sdk/**/*.h", "sdk/**/*.hpp"},
		why: "reads the comments of every tracked C-family source file under src/ and sdk/"},
	"internal/patchwiring": {globs: []string{"CMakeLists.txt", "**/CMakeLists.txt", "**/*.cmake"},
		why: "pch_skip_scope_test reads every CMakeLists.txt and *.cmake file of the tree for a test-side SKIP_PRECOMPILE_HEADERS source setter (#2903)"},
	"internal/gameharness": {globs: []string{"tools/scenario/scenarios/*.yaml"},
		why: "walks the install, the prefix template and the copy it is given at run time, and temporary trees its tests make; its scenario test reads every file of tools/scenario/scenarios"},
	"internal/policy": {scanner: "go-policy", globs: []string{"src/**/*.c", "src/**/*.cc", "src/**/*.cpp", "src/**/*.h", "src/**/*.hpp", "src/**/*.inc", "src/**/*.inl", "sdk/**/*.c", "sdk/**/*.cc", "sdk/**/*.cpp", "sdk/**/*.h", "sdk/**/*.hpp", "sdk/**/*.inc", "sdk/**/*.inl"},
		why: "reads every tracked tools/*.py and tools/*.go; memory_reader_test.go reads every tracked C-family source under src/ and sdk/ for a read of available memory outside the one reader (ADR 0045 decision 8)"},
	"internal/combatwiring": {globs: []string{"src/runtime/**/*.cpp", "src/runtime/**/*.h", "src/combat/**/*.cpp", "src/combat/**/*.h"},
		why: "equip_init_owner_test.go walks src/runtime and src/combat for the one owner of EquipInit's address (#2876)"},
	"internal/questwiring": {globs: []string{"**"}, why: "deleted_plugin_name_test reads every tracked file, and its other tests read src/quest, docs and tools/internal"},
	"internal/treetests":   {why: "Discover reads the tracked files of the repository it is given (the basename and directory rules depend on all of them); its tests read only temporary repositories"},
	"internal/testshelf": {globs: []string{"src/**/*.cpp", "src/**/*.cc", "src/**/*.h", "src/quest/host_tests/**/*.cmake", "src/quest/host_tests/**/CMakeLists.txt"},
		why: "treeHas reads the C++ sources and the host tests' CMake files for the shelf's entries"},
	"cmd/standards-audit": {globs: []string{"**/*.cpp", "src/core/hooking.h"},
		why: "rawhook_test.go walks every non-test .cpp of the repository for the raw-install form ADR 0034 H2 forbids, and reads src/core/hooking.h for the namespace it guards"},
	"cmd/content-set":      {why: "reads the pack, set, base and stock folders it is given (external inputs named by the six NEVR_CONTENT_* variables), lists the stock manifests folder, and writes the tar it makes; it reads no repository file"},
	"cmd/quest-keystore":   {why: "walks a temporary directory the test makes"},
	"cmd/run-copy":         {why: "walks a copy of a game install"},
	"cmd/test-map":         {why: "lists the tracked files of the checkout it maps; a changed path is mapped by this generator"},
	"internal/questrepack": {why: "walks a staged pack directory the test makes"},
	"internal/testmap":     {why: "lists the tracked files to check each has a map entry; test-changed refuses a changed path the map lacks"},
}

// walkScanners derives a scanner for each Python test that walks the repository, and checks that each Go package that
// walks a tree is declared in goWalks.
func (m *mapper) walkScanners(decl map[string]goWalk) ([]testmap.Scanner, error) {
	py, err := treetests.PyWalkScanners(m.tracked, m.readRepo)
	if err != nil {
		return nil, err
	}
	var out []testmap.Scanner
	for _, s := range py {
		out = append(out, testmap.Scanner{Name: s.Name, Globs: s.Globs, Tests: s.Tests})
	}
	var undeclared, stale []string
	for _, rel := range m.goPkgs {
		walks := false
		for _, f := range m.tracked {
			if path.Dir(f) != "tools/"+rel || !strings.HasSuffix(f, ".go") {
				continue
			}
			text, err := m.readRepo(f)
			if err != nil {
				return nil, err
			}
			if goWalkRe.MatchString(text) {
				walks = true
			}
		}
		w, ok := decl[rel]
		switch {
		case walks && !ok:
			undeclared = append(undeclared, "tools/"+rel)
		case ok && !walks:
			stale = append(stale, "tools/"+rel)
		case ok && len(w.globs) > 0:
			out = append(out, walkScanner(strings.ReplaceAll(rel, "/", "-"), testmap.KindGo+":"+rel, w.globs))
		}
	}
	if len(undeclared) > 0 {
		return nil, failure{exitUncovered, fmt.Sprintf(
			"%d Go package(s) walk a tree and are not in goWalks (tools/cmd/test-map/walkers.go): %s. Declare the globs the "+
				"package reads, or the reason it reads no repository file", len(undeclared), strings.Join(undeclared, ", "))}
	}
	if len(stale) > 0 {
		return nil, failure{exitUncovered, fmt.Sprintf("goWalks names package(s) whose Go text walks no tree: %s", strings.Join(stale, ", "))}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Name < out[j].Name })
	return out, nil
}
