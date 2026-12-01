package main

import (
	"github.com/EchoTools/nevr-runtime/tools/internal/testmap"
	"github.com/EchoTools/nevr-runtime/tools/internal/treetests"
)

// fixedRule covers each tracked file its glob matches with its tests. why says what the tests are for.
type fixedRule struct {
	glob  string
	tests []string
	why   string
}

// fixedRules are the build rows of the coverage a file gets without a reference: the build inputs of CMake, the host, the
// libovr stub and the scripting host, which a build tree adds ids to. The rules that need no build tree (the suites under tests/,
// and the files a named check or test reads) are treetests.FixedRules, which discovery applies as well.
var fixedRules = []fixedRule{
	{"CMakeLists.txt", []string{testmap.BuildTarget}, "the top-level build: every shipped artifact depends on it"},
	{"CMakePresets.json", []string{testmap.BuildTarget}, "the presets every build configures from"},
	{"vcpkg.json", []string{testmap.BuildTarget}, "the dependencies every build installs"},
	{"vcpkg-configuration.json", []string{testmap.BuildTarget}, "the registries vcpkg installs from"},
	{".vcpkg-commit", []string{testmap.BuildTarget}, "the vcpkg commit the build pins"},
	{"cmake/**", []string{testmap.BuildTarget}, "CMake modules every target includes"},
	{"extern/CMakeLists.txt", []string{testmap.BuildTarget}, "the build of the external libraries"},
	{"src/runtime/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the runtime's build"},
	{"src/runtime/tests/targets/*.cmake", []string{testmap.BuildTarget}, "a test target the runtime's CMake file includes: a change to it changes what the build compiles"},
	{"src/core/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the core's build"},
	{"src/abi/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the ABI's build"},
	{"src/modules/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of a static module's build"},
	{"src/combat/**/CMakeLists.txt", []string{testmap.BuildTarget}, "the combat core's build: it picks up the test fragments"},
	{"src/nevr_api/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the protocol's build"},
	{"src/launcher/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the launcher's build"},
	{"sdk/**/CMakeLists.txt", []string{testmap.BuildTarget}, "a target of the plugin SDK's build"},
	{"src/libovr_stub/**", []string{testmap.BuildTarget}, "the libovr stub the top-level build adds (its exports.def reaches the link by a flag, not as a ninja input)"},
	{"src/runtime/host/**", []string{"host-seams", "pe-contract"}, "the host's seams and the PE contract of the built host"},
	{"installer/**", []string{"just:test-installer"}, "the installer's own tests (the build tree adds the ids of the files the runtime links)"},
	{"src/scripting/**", []string{"just:test-scripting"}, "the scripting host, built and tested by test-scripting"},
}

// scanners are the checks that read every file their globs match, wherever it lives. The tests that walk the tree are
// scanners too, derived from their text by walkScanners (walkers.go).
var scanners = []testmap.Scanner{
	{Name: "go-policy", Globs: []string{"tools/**/*.go", "tools/**/*.py"}, Tests: []string{"go:internal/policy"}},
	{Name: "one-home", Globs: []string{"**/*.md"}, Tests: []string{"go:cmd/one-home"}},
	// tools/verify_doc_paths.py reads every tracked Markdown file and the C and C++ sources (its SOURCE_GLOBS).
	{Name: "doc-paths", Globs: []string{"**/*.md", "**/*.cpp", "**/*.h", "**/*.hpp"}, Tests: []string{"doc-paths"}},
}

// targets are the commands a test id names. {preset} stands for the build preset.
var targets = map[string][]string{
	testmap.BuildTarget: {"just", "build"},
	"host-seams":        {"python3", "tools/verify_host_seams.py", "build/{preset}"},
	"pe-contract": {"python3", "tools/verify_pe_contract.py", "--dll", "build/{preset}/bin/BugSplat64.dll",
		"--runtime-dll", "build/{preset}/bin/nevr-runtime.dll"},
	"crash-ingest-vet": {"go", "-C", "tests/crash-ingest", "vet", "./..."},
	"agents-imports":   {"python3", "tools/verify_agents_imports.py"},
	"log-rules":        {"python3", "tools/verify_log_rules.py"},
	"doc-paths":        {"python3", "tools/verify_doc_paths.py"},
}

// reasonFor is the reason a file with no test of its own has none (treetests.ReasonFor holds the table).
func reasonFor(f string) (string, bool) { return treetests.ReasonFor(f) }

// about is the prose the map carries about itself.
var about = []string{
	"The map just test-changed reads (tools/cmd/test-changed). It is written by just test-map (tools/cmd/test-map) from the",
	"build trees, the Quest presets, the Go packages and the tests' own text: never by hand. Each tracked file is in exactly",
	"one component, the one of its directory: its tests in files, or in none the reason it has no test of its own.",
	"A file's tests are its own, then those of each scanner whose globs match it; a test that walks the tree (rglob, glob,",
	"iterdir, os.walk or git ls-files over the repository) is a scanner the generator derives from its text (walkers.go).",
	"A test id is a target below, or",
	"gtest:<binary> (just test-auth-unit <binary>), just:<recipe>, go:<package under tools/> (go -C tools test -count=1 ./<package>)",
	"or pytest:<name> (tools/tests/<name>.py). {preset} in a target is the build preset, else mingw-release.",
	"A land runs only the fast unit tests: the heavy ids (internal/testmap heavy.go) are listed and skipped by test-changed,",
	"and run by test-changed -heavy.",
}
