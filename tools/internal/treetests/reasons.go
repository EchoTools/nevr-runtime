package treetests

import "strings"

// A reason says why a file has no test of its own. It applies only to a file that no rule gave a test, so the first row that
// matches a file gives its reason.
type reason struct {
	match func(string) bool
	why   string
}

// reasons are the kinds of file that have no test of their own, in the order the first match decides.
var reasons = []reason{
	{match: func(f string) bool { return strings.HasPrefix(f, ".claude/") },
		why: "agent instructions: no test of its own; the Markdown scanners (one-home, doc-paths) read it"},
	{match: func(f string) bool { return strings.HasSuffix(f, ".md") },
		why: "documentation: only the scanners read it"},
	{match: func(f string) bool { return strings.HasPrefix(f, "docs/") },
		why: "documentation: no test of its own; the Markdown scanners (one-home, doc-paths) read it"},
	{match: func(f string) bool { return strings.HasPrefix(f, "tools/echomod/") },
		why: "ADR 0044 'Where Python stays': no test in tools/tests names tools/echomod"},
	{match: func(f string) bool { return strings.HasPrefix(f, "certs/") },
		why: "local signing CA scripts (just generate-certs, just sign): no test runs them"},
	{match: func(f string) bool { return strings.HasPrefix(f, "sdk/include/nevr/pc/") },
		why: "SDK header for PC plugins: no target in this tree compiles it (plugins build in nevr-runtime-plugins)"},
	{match: func(f string) bool { return strings.HasPrefix(f, ".github/") },
		why: "GitHub configuration: no test reads this file"},
	{match: func(f string) bool { return strings.HasPrefix(f, "third_party/") },
		why: "a vendored third-party notice: no test reads it"},
	{match: func(f string) bool {
		return f == "tools/log_call_census.py" || f == "tools/gen_hwdump_vk_fields.py" || f == "tools/symbol_candidates.txt"
	}, why: "a one-off tool or data file: no test runs or reads it"},
	{match: func(f string) bool {
		return f == ".clang-format" || f == ".gitmodules" || f == "LICENSE" || f == "NOTICE"
	}, why: "repository metadata: no test reads this file"},
}

// ReasonFor is the reason a file with no test of its own has none.
func ReasonFor(file string) (string, bool) {
	for _, r := range reasons {
		if r.match(file) {
			return r.why, true
		}
	}
	return "", false
}

// cppTrees are the directories of C++ sources that a build tree lists the inputs of. A file inside one can be an input of a test
// whatever its kind (the Quest build lists src/quest/combat/README.md; a vendored source or an SDK header can be compiled by a test
// binary), so it stays with the committed map even when its kind has a reason.
var cppTrees = []string{"src/", "sdk/", "third_party/", "extern/"}

// reasonInScope reports whether file has a reason for having no test and is outside the C++ trees: discovery is then the whole map
// for the file, and having none is a fact of the tree.
func reasonInScope(file string) bool {
	for _, tree := range cppTrees {
		if strings.HasPrefix(file, tree) {
			return false
		}
	}
	_, has := ReasonFor(file)
	return has
}
