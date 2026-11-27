package patchwiring

import (
	"fmt"
	"io/fs"
	"os"
	"path"
	"regexp"
	"sort"
	"strings"
	"testing"
	"testing/fstest"
)

// #2903: a test must not switch the precompiled header off through a source file that a production target compiles too.
//
// CMake's own documentation for set_source_files_properties: "By default, source file properties are only visible to targets
// added in the same directory (CMakeLists.txt)". A test fragment that src/runtime/CMakeLists.txt reads (the files under
// src/runtime/tests/targets) is in the directory scope of the production target nevr_runtime, so a SKIP_PRECOMPILE_HEADERS
// set there on a source that nevr_runtime also compiles drops the header from nevr_runtime's compile edge as well: 81
// production edges lost it whenever BUILD_TESTING was on. The form that stays inside the test is DISABLE_PRECOMPILE_HEADERS on
// the test target itself (a target property, "Disables the precompilation of header files specified by PRECOMPILE_HEADERS
// property").
//
// The rule is textual, read from the CMake files with no configure. A setter is a violation when all of these hold:
//   - it sets SKIP_PRECOMPILE_HEADERS as a source property (set_source_files_properties, or set_property(SOURCE ... PROPERTY));
//   - it is test-side: its file is under a tests directory or is named test_*.cmake or *_test.cmake, or its call sits inside
//     an if() whose condition names BUILD_TESTING;
//   - its directory scope is the nearest directory at or above the file that holds a CMakeLists.txt;
//   - the source it names is one that the production side of that scope names: a source file written in, or expanded into, a call
//     of a CMake file under that directory that is not test-side and not inside a BUILD_TESTING block (a target's source list,
//     a set() or glob of sources, a production-side property call).
//
// A ${NAME} argument is expanded from the tree's set(NAME ...), list(APPEND NAME ...) and file(GLOB|GLOB_RECURSE NAME ...) calls
// (a glob is listed from the tree, a file under a tests directory left out); the variables are one map for the whole tree, so two
// unrelated variables of one name are read as one.
//
// What it cannot see. The test log names these as "not judged": a setter whose source is a variable that nothing in the tree
// defines, a setter with DIRECTORY or TARGET_DIRECTORY (the property goes to another scope), a glob pattern or a source in a
// generator expression that it cannot resolve. These it cannot name, and only the configure comparison of #2903 (build.ninja
// before and after) sees them: a setter inside a function or macro that a production file defines and test-side code calls (it is
// judged as the production file's), a foreach variable, and a test-side set_target_properties that turns the header off on a
// production target. The scan walks the file system, so a CMake file that is not tracked is read too.

const (
	skipProperty     = "SKIP_PRECOMPILE_HEADERS"
	cmakeListsName   = "CMakeLists.txt"
	cmakeFragmentExt = ".cmake"
	testTargetPrefix = "test_"
	buildTesting     = "BUILD_TESTING"
	notBuildTesting  = "NOT " + buildTesting
	setSourceProps   = "set_source_files_properties"
	setProperty      = "set_property"
	sourceKeyword    = "SOURCE"
	propertyKeyword  = "PROPERTY"
	propertiesKW     = "PROPERTIES"
	directoryKW      = "DIRECTORY"
	targetDirKW      = "TARGET_DIRECTORY"
	appendKW         = "APPEND"
	appendStringKW   = "APPEND_STRING"
	testsSegment     = "tests"
	sourceDirVar     = "${CMAKE_SOURCE_DIR}"
	projectDirVar    = "${PROJECT_SOURCE_DIR}"
	listDirVar       = "${CMAKE_CURRENT_LIST_DIR}"
	currentDirVar    = "${CMAKE_CURRENT_SOURCE_DIR}"
	pairSize         = 2
	maxVarDepth      = 4
	genexPrefix      = "$<"
	itemsAfterTwo    = 2
	bracketOpen      = "#[["
	bracketClose     = "]]"
	globRecursive    = "GLOB_RECURSE"
	globPlain        = "GLOB"
)

var skippedDirs = map[string]bool{".git": true, "build": true, "extern": true, "dist": true, "node_modules": true, "_temp": true, ".claude": true}

var (
	sourceFileName = regexp.MustCompile(`\.(?:cpp|cc|cxx|c)$`)
	sourceName     = regexp.MustCompile(`\.(?:cpp|cc|cxx|c)\b`)
	addTargetCall  = regexp.MustCompile(`(?i)^add_(?:library|executable)$`)
)

// cmakeCall is one command of a CMake file: its name, its arguments split on white space with quotes removed, and its 1-based line.
type cmakeCall struct {
	name string
	args []string
	line int
}

// endOfComment returns the index after the comment that starts at text[at], and the newlines inside it: a line comment ends before
// its newline, a bracket comment (#[[ ... ]]) at its closing ]].
func endOfComment(text string, at int) (end, newlines int) {
	if strings.HasPrefix(text[at:], bracketOpen) {
		if n := strings.Index(text[at:], bracketClose); n >= 0 {
			end = at + n + len(bracketClose)
			return end, strings.Count(text[at:end], "\n")
		}
		return len(text), strings.Count(text[at:], "\n")
	}
	end = at
	for end < len(text) && text[end] != '\n' {
		end++
	}
	return end, 0
}

// parseCMake returns the commands of a CMake text in order. A # comment (outside quotes) is dropped, a call may span lines, and
// parentheses inside quotes or nested in the arguments are balanced.
func parseCMake(text string) []cmakeCall {
	var calls []cmakeCall
	i, line := 0, 1
	for i < len(text) {
		c := text[i]
		switch {
		case c == '\n':
			line++
			i++
		case c == '#':
			var skipped int
			i, skipped = endOfComment(text, i)
			line += skipped
		case c == ' ' || c == '\t' || c == '\r':
			i++
		default:
			start, startLine := i, line
			for i < len(text) && text[i] != '(' && text[i] != '\n' && text[i] != '#' {
				i++
			}
			if i >= len(text) || text[i] != '(' {
				continue
			}
			name := strings.TrimSpace(text[start:i])
			i++
			depth, quoted := 1, false
			var body strings.Builder
			for i < len(text) && depth > 0 {
				ch := text[i]
				switch {
				case ch == '\n':
					line++
					body.WriteByte(' ')
				case ch == '"' && (i == 0 || text[i-1] != '\\'):
					quoted = !quoted
					body.WriteByte(ch)
				case ch == '#' && !quoted:
					var skipped int
					i, skipped = endOfComment(text, i)
					line += skipped
					continue
				case ch == '(' && !quoted:
					depth++
					body.WriteByte(ch)
				case ch == ')' && !quoted:
					depth--
					if depth > 0 {
						body.WriteByte(ch)
					}
				default:
					body.WriteByte(ch)
				}
				i++
			}
			calls = append(calls, cmakeCall{name: name, args: splitArgs(body.String()), line: startLine})
		}
	}
	return calls
}

// splitArgs splits arguments on white space; a double-quoted argument is one argument with its quotes removed.
func splitArgs(s string) []string {
	var out []string
	var cur strings.Builder
	quoted, started := false, false
	flush := func() {
		if started {
			out = append(out, cur.String())
		}
		cur.Reset()
		started = false
	}
	for i := 0; i < len(s); i++ {
		ch := s[i]
		switch {
		case ch == '"' && (i == 0 || s[i-1] != '\\'):
			quoted = !quoted
			started = true
		case !quoted && (ch == ' ' || ch == '\t' || ch == '\r'):
			flush()
		default:
			cur.WriteByte(ch)
			started = true
		}
	}
	flush()
	return out
}

// skipSetter is one call that sets SKIP_PRECOMPILE_HEADERS as a source property.
type skipSetter struct {
	file        string
	line        int
	command     string
	sources     []string
	otherScope  bool // DIRECTORY or TARGET_DIRECTORY names another scope
	inTestBlock bool // the call is inside an if() that names BUILD_TESTING
}

// skipSetterOf returns the setter a call is, when it is one.
func skipSetterOf(c cmakeCall) (skipSetter, bool) {
	switch strings.ToLower(c.name) {
	case setSourceProps:
		return setSourcePropsSetter(c)
	case setProperty:
		return setPropertySetter(c)
	}
	return skipSetter{}, false
}

func setSourcePropsSetter(c cmakeCall) (skipSetter, bool) {
	at := indexOf(c.args, propertiesKW)
	if at < 0 {
		return skipSetter{}, false
	}
	found := false
	for i := at + 1; i < len(c.args); i += pairSize {
		if c.args[i] == skipProperty {
			found = true
		}
	}
	if !found {
		return skipSetter{}, false
	}
	s := skipSetter{line: c.line, command: setSourceProps}
	s.sources, s.otherScope = sourceTokens(c.args[:at], false)
	return s, true
}

func setPropertySetter(c cmakeCall) (skipSetter, bool) {
	if len(c.args) == 0 || c.args[0] != sourceKeyword {
		return skipSetter{}, false
	}
	at := indexOf(c.args, propertyKeyword)
	if at < 0 || at+1 >= len(c.args) || c.args[at+1] != skipProperty {
		return skipSetter{}, false
	}
	s := skipSetter{line: c.line, command: setProperty + "(SOURCE)"}
	s.sources, s.otherScope = sourceTokens(c.args[1:at], true)
	return s, true
}

// sourceTokens returns the file arguments of a source-property call and whether DIRECTORY or TARGET_DIRECTORY appears. After
// either keyword the tokens are directories or targets, and APPEND and APPEND_STRING are options, none of them sources.
func sourceTokens(args []string, dropOptions bool) (sources []string, otherScope bool) {
	for _, a := range args {
		switch {
		case a == directoryKW || a == targetDirKW:
			otherScope = true
		case otherScope:
		case dropOptions && (a == appendKW || a == appendStringKW):
		default:
			sources = append(sources, a)
		}
	}
	return sources, otherScope
}

func indexOf(list []string, s string) int {
	for i, x := range list {
		if x == s {
			return i
		}
	}
	return -1
}

// testBlocks follows the if() blocks of one file and says whether the current call sits in a branch that is a test block: one
// whose condition names BUILD_TESTING, or the else() of one whose condition was NOT BUILD_TESTING.
type testBlocks struct{ frames []blockFrame }

type blockFrame struct{ test, negated bool }

// feed updates the blocks with a call; it ignores every call that is not if, elseif, else or endif.
func (b *testBlocks) feed(c cmakeCall) {
	switch strings.ToLower(c.name) {
	case "if":
		b.frames = append(b.frames, blockFrame{test: mentionsBuildTesting(c.args), negated: negatesBuildTesting(c.args)})
	case "elseif":
		if n := len(b.frames); n > 0 {
			prev := b.frames[n-1].negated
			b.frames[n-1] = blockFrame{test: mentionsBuildTesting(c.args) || prev, negated: prev || negatesBuildTesting(c.args)}
		}
	case "else":
		if n := len(b.frames); n > 0 {
			b.frames[n-1] = blockFrame{test: b.frames[n-1].negated}
		}
	case "endif":
		if n := len(b.frames); n > 0 {
			b.frames = b.frames[:n-1]
		}
	}
}

func (b *testBlocks) inTest() bool {
	for _, f := range b.frames {
		if f.test {
			return true
		}
	}
	return false
}

func negatesBuildTesting(args []string) bool {
	return strings.Contains(strings.Join(args, " "), notBuildTesting)
}

// skipSettersIn returns every SKIP_PRECOMPILE_HEADERS source setter of a file, each marked with whether it sits in a BUILD_TESTING block.
func skipSettersIn(file, text string) []skipSetter {
	var out []skipSetter
	var blocks testBlocks
	for _, c := range parseCMake(text) {
		blocks.feed(c)
		if s, ok := skipSetterOf(c); ok {
			s.file = file
			s.inTestBlock = blocks.inTest()
			out = append(out, s)
		}
	}
	return out
}

func mentionsBuildTesting(args []string) bool {
	cond := strings.Join(args, " ")
	return strings.Contains(cond, buildTesting) && !strings.Contains(cond, notBuildTesting)
}

// isTestFile reports whether a CMake file is test-side by its path: under a tests directory, or named test_*.cmake or *_test.cmake.
func isTestFile(file string) bool {
	for _, seg := range strings.Split(path.Dir(file), "/") {
		if seg == testsSegment {
			return true
		}
	}
	base := path.Base(file)
	return strings.HasSuffix(base, cmakeFragmentExt) && (strings.HasPrefix(base, testTargetPrefix) || strings.HasSuffix(strings.TrimSuffix(base, cmakeFragmentExt), "_test"))
}

// scopeDir is the directory scope of a CMake file: the nearest directory at or above it that holds a CMakeLists.txt.
func scopeDir(fsys fs.FS, file string) string {
	dir := path.Dir(file)
	for {
		if _, err := fs.Stat(fsys, path.Join(dir, cmakeListsName)); err == nil {
			return dir
		}
		if dir == "." {
			return "."
		}
		dir = path.Dir(dir)
	}
}

// productionTargets returns the names of the non-test targets a directory's CMakeLists.txt creates.
func productionTargets(fsys fs.FS, dir string) []string {
	b, err := fs.ReadFile(fsys, path.Join(dir, cmakeListsName))
	if err != nil {
		return nil
	}
	var out []string
	for _, c := range parseCMake(string(b)) {
		if addTargetCall.MatchString(c.name) && len(c.args) > 0 && !strings.HasPrefix(c.args[0], testTargetPrefix) {
			out = append(out, c.args[0])
		}
	}
	return out
}

// productionSources returns the source files that the production side of a directory scope names: every source-file argument of a
// call, in each CMake file under the scope directory that is not test-side, outside every BUILD_TESTING block, as a path from
// the repository root. A ${NAME} argument is expanded from the tree's set(), list(APPEND) and file(GLOB) results first. An
// argument that holds a generator expression and a source name is noted as not judged.
func (r *pchSkipReport) productionSources(fsys fs.FS, scope string) map[string]bool {
	out := map[string]bool{}
	files, err := cmakeFilesIn(fsys)
	if err != nil {
		return out
	}
	for _, f := range files {
		if isTestFile(f) || (scope != "." && !strings.HasPrefix(f, scope+"/")) {
			continue
		}
		b, err := fs.ReadFile(fsys, f)
		if err != nil {
			continue
		}
		own := scopeDir(fsys, f)
		var blocks testBlocks
		for _, c := range parseCMake(string(b)) {
			blocks.feed(c)
			if blocks.inTest() {
				continue
			}
			for _, a := range r.expand(c.args, maxVarDepth) {
				switch {
				case sourceFileName.MatchString(a):
					if p, ok := resolve(a, f, own); ok {
						out[p] = true
					} else {
						r.note(fmt.Sprintf("%s:%d: %s names the source %s, which the rule does not resolve", f, c.line, c.name, a))
					}
				case strings.Contains(a, genexPrefix) && sourceName.MatchString(a):
					r.note(fmt.Sprintf("%s:%d: %s holds a generator expression with a source name, %s, that the rule does not read", f, c.line, c.name, a))
				}
			}
		}
	}
	return out
}

// note records a not-judged item once.
func (r *pchSkipReport) note(msg string) {
	if indexOf(r.unseen, msg) < 0 {
		r.unseen = append(r.unseen, msg)
	}
}

// resolve turns a source argument into a path from the repository root, or reports that it cannot (a variable it does not know).
func resolve(arg, file, scope string) (string, bool) {
	listDir := path.Dir(file)
	r := strings.NewReplacer(sourceDirVar+"/", "", projectDirVar+"/", "", listDirVar, listDir, currentDirVar, scope)
	p := r.Replace(arg)
	if strings.Contains(p, "$") {
		return "", false
	}
	if !strings.HasPrefix(arg, "${") {
		p = path.Join(scope, p)
	}
	return path.Clean(p), true
}

// cmakeFilesIn lists the CMakeLists.txt and *.cmake files of a tree, skipping build output, vendored trees and worktrees.
func cmakeFilesIn(fsys fs.FS) ([]string, error) {
	var out []string
	err := fs.WalkDir(fsys, ".", func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			if skippedDirs[d.Name()] && p != "." {
				return fs.SkipDir
			}
			return nil
		}
		if d.Name() == cmakeListsName || strings.HasSuffix(d.Name(), cmakeFragmentExt) {
			out = append(out, p)
		}
		return nil
	})
	return out, err
}

// pchSkipReport is what the scan found.
type pchSkipReport struct {
	vars       map[string][]string // set(NAME item...) of the tree: what ${NAME} stands for, the items of every definition together
	setters    int                 // SKIP_PRECOMPILE_HEADERS source setters read
	violations []string            // each is a message with file:line
	unseen     []string            // setters the rule cannot judge, each with the reason
}

// define records what a call gives a variable: set(NAME items...), list(APPEND NAME items...) and file(GLOB|GLOB_RECURSE NAME
// patterns...), the last as the files that match in the tree (a source under a tests directory is left out: it is not production).
func (r *pchSkipReport) define(fsys fs.FS, file string, c cmakeCall) {
	switch strings.ToLower(c.name) {
	case "set":
		if len(c.args) > 1 {
			r.vars[c.args[0]] = append(r.vars[c.args[0]], c.args[1:]...)
		}
	case "list":
		if len(c.args) > itemsAfterTwo && strings.EqualFold(c.args[0], "APPEND") {
			r.vars[c.args[1]] = append(r.vars[c.args[1]], c.args[itemsAfterTwo:]...)
		}
	case "file":
		if len(c.args) > itemsAfterTwo && (c.args[0] == globPlain || c.args[0] == globRecursive) {
			r.globInto(fsys, file, c.args[0], c.args[1], c.args[itemsAfterTwo:])
		}
	}
}

func (r *pchSkipReport) globInto(fsys fs.FS, file, verb, name string, args []string) {
	recursive := verb == globRecursive
	scope := scopeDir(fsys, file)
	for i := 0; i < len(args); i++ {
		switch args[i] {
		case "CONFIGURE_DEPENDS":
			continue
		case "LIST_DIRECTORIES", "RELATIVE":
			i++
			continue
		}
		pat, ok := resolve(args[i], file, scope)
		if !ok {
			r.note(fmt.Sprintf("%s: file(%s %s) names the pattern %s, which the rule does not resolve", file, verb, name, args[i]))
			continue
		}
		dir, base := path.Dir(pat), path.Base(pat)
		match := func(p string, d fs.DirEntry) {
			if ok, _ := path.Match(base, path.Base(p)); ok && !d.IsDir() && !hasSegment(p, testsSegment) {
				r.vars[name] = append(r.vars[name], sourceDirVar+"/"+p)
			}
		}
		if recursive {
			_ = fs.WalkDir(fsys, dir, func(p string, d fs.DirEntry, err error) error {
				if err != nil {
					return nil
				}
				if d.IsDir() && skippedDirs[d.Name()] && p != dir {
					return fs.SkipDir
				}
				match(p, d)
				return nil
			})
			continue
		}
		entries, _ := fs.ReadDir(fsys, dir)
		for _, e := range entries {
			match(path.Join(dir, e.Name()), e)
		}
	}
}

func hasSegment(p, seg string) bool {
	for _, s := range strings.Split(path.Dir(p), "/") {
		if s == seg {
			return true
		}
	}
	return false
}

// scanPchSkip applies the rule to every CMake file of a tree.
func scanPchSkip(fsys fs.FS) (pchSkipReport, error) {
	rep := pchSkipReport{vars: map[string][]string{}}
	files, err := cmakeFilesIn(fsys)
	if err != nil {
		return rep, err
	}
	sort.Strings(files)
	for _, f := range files {
		b, err := fs.ReadFile(fsys, f)
		if err != nil {
			return rep, err
		}
		for _, c := range parseCMake(string(b)) {
			rep.define(fsys, f, c)
		}
	}
	for _, f := range files {
		b, err := fs.ReadFile(fsys, f)
		if err != nil {
			return rep, err
		}
		for _, s := range skipSettersIn(f, string(b)) {
			rep.setters++
			rep.judge(fsys, s)
		}
	}
	return rep, nil
}

func (r *pchSkipReport) judge(fsys fs.FS, s skipSetter) {
	where := fmt.Sprintf("%s:%d", s.file, s.line)
	if !s.inTestBlock && !isTestFile(s.file) {
		return // a production setter: it is the production side's own choice
	}
	if s.otherScope {
		r.unseen = append(r.unseen, where+": "+s.command+" names DIRECTORY or TARGET_DIRECTORY, so its scope is another directory")
		return
	}
	scope := scopeDir(fsys, s.file)
	owner := "its production side"
	if targets := productionTargets(fsys, scope); len(targets) > 0 {
		owner = targets[0]
	}
	production := r.productionSources(fsys, scope)
	for _, src := range r.expand(s.sources, maxVarDepth) {
		p, ok := resolve(src, s.file, scope)
		if !ok {
			r.unseen = append(r.unseen, where+": "+s.command+" names "+src+", a variable the rule does not resolve")
			continue
		}
		if !production[p] {
			continue // the scope's production side does not name it: no production edge in this scope compiles it
		}
		r.violations = append(r.violations, fmt.Sprintf(
			"%s: %s sets %s on %s in the directory scope %s, where %s compiles it: the production edge loses the precompiled header too. "+
				"Set DISABLE_PRECOMPILE_HEADERS ON on the test target instead",
			where, s.command, skipProperty, p, scope, owner))
	}
}

// expand replaces each argument that is exactly ${NAME} by the items set(NAME ...) gives it anywhere in the tree, to a depth; an
// argument that stays a variable is left for resolve to report.
func (r *pchSkipReport) expand(args []string, depth int) []string {
	var out []string
	for _, a := range args {
		name, whole := strings.CutPrefix(a, "${")
		name, whole2 := strings.CutSuffix(name, "}")
		items, defined := r.vars[name]
		if whole && whole2 && defined && depth > 0 && !strings.Contains(name, "$") {
			out = append(out, r.expand(items, depth-1)...)
			continue
		}
		if depth > 0 {
			a = r.substitute(a)
		}
		out = append(out, strings.Split(a, ";")...)
	}
	return out
}

var inlineVar = regexp.MustCompile(`\$\{([A-Za-z0-9_]+)\}`)

// substitute replaces each ${NAME} inside an argument by the item of set(NAME item), for a variable with exactly one item.
func (r *pchSkipReport) substitute(a string) string {
	return inlineVar.ReplaceAllStringFunc(a, func(m string) string {
		if items := r.vars[m[len("${"):len(m)-len("}")]]; len(items) == 1 {
			return items[0]
		}
		return m
	})
}

// problems returns what makes a scan fail: a scan that read no setter at all (the subject has vanished, so the rule guards nothing)
// and each violation.
func (r pchSkipReport) problems() []string {
	if r.setters == 0 {
		return []string{"subject vanished: no SKIP_PRECOMPILE_HEADERS source setter was read in the tree"}
	}
	return r.violations
}

func TestNoTestFragmentSkipsThePrecompiledHeaderOfAProductionSource(t *testing.T) {
	t.Parallel()
	rep, err := scanPchSkip(os.DirFS(root(t)))
	if err != nil {
		t.Fatal(err)
	}
	for _, u := range rep.unseen {
		t.Logf("not judged: %s", u)
	}
	if p := rep.problems(); len(p) > 0 {
		t.Errorf("%d problem(s):\n%s", len(p), strings.Join(p, "\n"))
	}
}

// Fixtures: a tree with the bad pattern is refused and each way out of it passes.

const (
	fixtureProdCMake = "add_library(nevr_runtime SHARED a.cpp log/symcache.cpp)\n"
	fixtureFragment  = "src/runtime/tests/targets/test_x.cmake"
	unseenInFixture  = 2
	wantViolations   = 2
	fixtureProdFile  = "${CMAKE_SOURCE_DIR}/src/runtime/log/symcache.cpp"
)

func tree(files map[string]string) fstest.MapFS {
	m := fstest.MapFS{}
	for name, body := range files {
		m[name] = &fstest.MapFile{Data: []byte(body)}
	}
	return m
}

func scanOf(t *testing.T, files map[string]string) pchSkipReport {
	t.Helper()
	rep, err := scanPchSkip(tree(files))
	if err != nil {
		t.Fatal(err)
	}
	return rep
}

func TestAFragmentSettingTheSkipOnAProductionSourceInTheProductionScopeIsRefused(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment:              "add_executable(test_x t.cpp)\nset_source_files_properties(" + fixtureProdFile + " PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], fixtureFragment+":2") ||
		!strings.Contains(rep.violations[0], "src/runtime/log/symcache.cpp") || !strings.Contains(rep.violations[0], "nevr_runtime") {
		t.Fatalf("violations = %q", rep.violations)
	}
}

func TestTheSourcePropertyFormOfSetPropertyIsRefusedToo(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment:              "set_property(SOURCE " + fixtureProdFile + " APPEND PROPERTY SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 {
		t.Fatalf("violations = %q", rep.violations)
	}
}

func TestADisableOnTheTestTargetPasses(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment:              "add_executable(test_x t.cpp)\nset_target_properties(test_x PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 0 || rep.setters != 0 {
		t.Fatalf("setters %d violations %q", rep.setters, rep.violations)
	}
}

func TestAFragmentInASubdirectoryScopeWithNoProductionTargetPasses(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt":              fixtureProdCMake,
		"src/runtime/tests/native/CMakeLists.txt": "include(a_test.cmake)\n",
		"src/runtime/tests/native/a_test.cmake":   "add_executable(test_a a.cpp)\nset_source_files_properties(" + fixtureProdFile + " PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if rep.setters != 1 || len(rep.violations) != 0 {
		t.Fatalf("setters %d violations %q", rep.setters, rep.violations)
	}
}

func TestASkipOnASourceTheProductionSideDoesNotNamePasses(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake + "if(BUILD_TESTING)\n  add_library(nevr_hooks STATIC log/other.cpp)\nendif()\n",
		fixtureFragment: "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_a.cpp ${CMAKE_SOURCE_DIR}/src/runtime/unlisted.cpp " +
			"${CMAKE_SOURCE_DIR}/src/runtime/log/other.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if rep.setters != 1 || len(rep.violations) != 0 {
		t.Fatalf("setters %d violations %q: a test source, an unlisted source and a source only a BUILD_TESTING block names are not production", rep.setters, rep.violations)
	}
}

func TestASourceTheProductionSideNamesInASubdirectoryIsProduction(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt":      fixtureProdCMake,
		"src/runtime/hook/CMakeLists.txt": "target_sources(nevr_runtime PRIVATE hook_guard.cpp)\n",
		fixtureFragment:                   "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 {
		t.Fatalf("violations = %q", rep.violations)
	}
}

func TestAProductionSetterIsNotJudged(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake + "set_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if rep.setters != 1 || len(rep.violations) != 0 {
		t.Fatalf("setters %d violations %q", rep.setters, rep.violations)
	}
}

func TestACallInABuildTestingBlockOfAProductionFileIsRefused(t *testing.T) {
	t.Parallel()
	body := fixtureProdCMake + "if(BUILD_TESTING)\n  set_source_files_properties(log/symcache.cpp\n    PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\nendif()\n"
	rep := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": body})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], "src/runtime/CMakeLists.txt:3") {
		t.Fatalf("violations = %q", rep.violations)
	}
	after := fixtureProdCMake + "if(BUILD_TESTING)\nendif()\nset_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n"
	if rep := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": after}); len(rep.violations) != 0 {
		t.Fatalf("a call after endif() is production-side: %q", rep.violations)
	}
	negated := fixtureProdCMake + "if(NOT BUILD_TESTING)\nset_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\nendif()\n"
	if rep := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": negated}); len(rep.violations) != 0 {
		t.Fatalf("if(NOT BUILD_TESTING) is not a test block: %q", rep.violations)
	}
}

func TestAnUnresolvedVariableAndAnotherScopeAreNamedNotJudged(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment: "set_source_files_properties(${files} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n" +
			"set_source_files_properties(" + fixtureProdFile + " DIRECTORY src/runtime/tests/native PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 0 || len(rep.unseen) != unseenInFixture {
		t.Fatalf("violations %q unseen %q", rep.violations, rep.unseen)
	}
	if !strings.Contains(rep.unseen[0], "${files}") || !strings.Contains(rep.unseen[1], "DIRECTORY") {
		t.Fatalf("unseen = %q", rep.unseen)
	}
}

func TestACommentedOutCallAndAnotherPropertyAreNotSetters(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment: "# set_source_files_properties(" + fixtureProdFile + " PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n" +
			"set_source_files_properties(" + fixtureProdFile + " PROPERTIES COMPILE_OPTIONS -O0)\n" +
			"set_source_files_properties(" + fixtureProdFile + " PROPERTIES COMPILE_DEFINITIONS SKIP_PRECOMPILE_HEADERS)\n",
	})
	if rep.setters != 0 {
		t.Fatalf("setters = %d", rep.setters)
	}
}

func TestAnAbsolutePathAndARelativePathResolveToTheSameSource(t *testing.T) {
	t.Parallel()
	for _, arg := range []string{"${CMAKE_SOURCE_DIR}/src/runtime/log/symcache.cpp", "log/symcache.cpp", "${CMAKE_CURRENT_LIST_DIR}/../../log/symcache.cpp"} {
		got, ok := resolve(arg, fixtureFragment, "src/runtime")
		if !ok || got != "src/runtime/log/symcache.cpp" {
			t.Errorf("resolve(%q) = %q, %v", arg, got, ok)
		}
	}
}

func TestASourceListVariableIsExpandedFromItsSet(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment: "set(_srcs ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_a.cpp ${CMAKE_SOURCE_DIR}/src/runtime/log/symcache.cpp)\n" +
			"set_source_files_properties(${_srcs} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], "src/runtime/log/symcache.cpp") || len(rep.unseen) != 0 {
		t.Fatalf("violations %q unseen %q", rep.violations, rep.unseen)
	}
}

func TestAScanThatReadNoSetterIsAProblemAndOneThatReadAProductionSetterIsNot(t *testing.T) {
	t.Parallel()
	if p := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": fixtureProdCMake}).problems(); len(p) != 1 || !strings.Contains(p[0], "subject vanished") {
		t.Fatalf("problems = %q", p)
	}
	prod := fixtureProdCMake + "set_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n"
	if p := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": prod}).problems(); len(p) != 0 {
		t.Fatalf("problems = %q", p)
	}
}

func TestBuildOutputAndVendoredTreesAreNotRead(t *testing.T) {
	t.Parallel()
	for _, dir := range []string{"build/x", "extern/foo", ".git/x"} {
		rep := scanOf(t, map[string]string{
			dir + "/CMakeLists.txt":     fixtureProdCMake,
			dir + "/tests/a_test.cmake": "set_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
		})
		if rep.setters != 0 {
			t.Errorf("%s was read: %d setters", dir, rep.setters)
		}
	}
}

// The runtime's own sources reach nevr_runtime through file(GLOB) and target_sources: the rule lists the glob from the tree.
func TestAGlobbedProductionSourceIsProduction(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		"src/runtime/hook/CMakeLists.txt": "file(GLOB HOOK_SOURCES CONFIGURE_DEPENDS LIST_DIRECTORIES false RELATIVE ${UNKNOWN} \"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp\")\n" +
			"target_sources(nevr_runtime PRIVATE ${HOOK_SOURCES})\n",
		"src/runtime/hook/hook_guard.cpp":   "",
		"src/runtime/hook/tests/helper.cpp": "",
		fixtureFragment: "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp ${CMAKE_SOURCE_DIR}/src/runtime/hook/tests/helper.cpp " +
			"PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], "src/runtime/hook/hook_guard.cpp") || len(rep.unseen) != 0 {
		t.Fatalf("violations %q unseen %q (the values of LIST_DIRECTORIES and RELATIVE are not patterns)", rep.violations, rep.unseen)
	}
}

func TestARecursiveGlobIsListedAndLeavesOutTestsDirectories(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake + "file(GLOB_RECURSE ALL ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)\ntarget_sources(nevr_runtime PRIVATE ${ALL})\n",
		"src/runtime/deep/er/x.cpp":  "",
		"src/runtime/tests/t.cpp":    "",
		fixtureFragment: "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/deep/er/x.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/t.cpp " +
			"PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], "deep/er/x.cpp") {
		t.Fatalf("violations = %q", rep.violations)
	}
}

func TestListAppendAddsToAVariable(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment: "set(_s ${CMAKE_SOURCE_DIR}/src/runtime/tests/t.cpp)\nlist(APPEND _s ${CMAKE_SOURCE_DIR}/src/runtime/log/symcache.cpp)\n" +
			"set_source_files_properties(${_s} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 {
		t.Fatalf("violations = %q", rep.violations)
	}
}

// An elseif that names BUILD_TESTING is a test block, and so is the else of if(NOT BUILD_TESTING).
func TestElseBranchesOfABuildTestingTest(t *testing.T) {
	t.Parallel()
	setter := "set_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n"
	cases := map[string]bool{
		"if(NEVR_X)\nelseif(BUILD_TESTING)\n" + setter + "endif()\n":             true,
		"if(NOT BUILD_TESTING)\nelse()\n" + setter + "endif()\n":                 true,
		"if(BUILD_TESTING)\nelse()\n" + setter + "endif()\n":                     false,
		"if(NOT BUILD_TESTING)\n" + setter + "else()\nendif()\n":                 false,
		"if(NOT BUILD_TESTING)\nelseif(NEVR_Y)\nelse()\n" + setter + "endif()\n": true,
		"if(NOT BUILD_TESTING)\nelseif(NEVR_Y)\n" + setter + "endif()\n":         true,
		"if(BUILD_TESTING)\nelseif(NEVR_Y)\n" + setter + "endif()\n":             false,
		"if(BUILD_TESTING)\nendif()\nif(NEVR_X)\n" + setter + "endif()\n":        false,
		"if(NEVR_X)\nif(BUILD_TESTING)\nendif()\n" + setter + "endif()\n":        false,
		"if(NEVR_X)\nif(BUILD_TESTING)\n" + setter + "endif()\nendif()\n":        true,
	}
	for body, want := range cases {
		rep := scanOf(t, map[string]string{"src/runtime/CMakeLists.txt": fixtureProdCMake + body})
		if got := len(rep.violations) == 1; got != want {
			t.Errorf("%q: violation = %v, want %v (%q)", body, got, want, rep.violations)
		}
	}
}

func TestAGeneratorExpressionAndAnUnresolvedGlobAreNamedNotJudged(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake + "target_sources(nevr_runtime PRIVATE $<$<BOOL:${X}>:log/gen.cpp>)\nfile(GLOB G ${UNKNOWN}/*.cpp)\n",
		fixtureFragment:              "set_source_files_properties(log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	joined := strings.Join(rep.unseen, "\n")
	if !strings.Contains(joined, "generator expression") || !strings.Contains(joined, "${UNKNOWN}/*.cpp") {
		t.Fatalf("unseen = %q", rep.unseen)
	}
}

func TestABracketCommentIsNotCode(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake,
		fixtureFragment: "#[[\nset_source_files_properties(" + fixtureProdFile + " PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n" +
			"]]\nset_source_files_properties(" + fixtureProdFile + " PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if len(rep.violations) != 1 || !strings.Contains(rep.violations[0], fixtureFragment+":4") {
		t.Fatalf("violations = %q (the call after the bracket comment is on line 4)", rep.violations)
	}
}

// A source written as ${VAR}/file.cpp, a quoted list with a semicolon, and an unresolved source of the production side.
func TestInlineVariablesAndSemicolonListsAreExpanded(t *testing.T) {
	t.Parallel()
	frag := "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/log/x.cpp ${CMAKE_SOURCE_DIR}/src/runtime/log/y.cpp " +
		"PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n"
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": "set(_d ${CMAKE_SOURCE_DIR}/src/runtime/log)\nadd_library(nevr_runtime SHARED ${_d}/x.cpp)\n" +
			"set(_s \"log/y.cpp;log/z.cpp\")\ntarget_sources(nevr_runtime PRIVATE ${_s})\n",
		fixtureFragment: frag,
	})
	if len(rep.violations) != wantViolations {
		t.Fatalf("violations = %q (x.cpp through ${_d}, y.cpp through the quoted list)", rep.violations)
	}
	unresolved := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": "add_library(nevr_runtime SHARED ${UNKNOWN}/x.cpp)\n",
		fixtureFragment:              frag,
	})
	if !strings.Contains(strings.Join(unresolved.unseen, "\n"), "${UNKNOWN}/x.cpp") {
		t.Fatalf("unseen = %q", unresolved.unseen)
	}
}

func TestAnUnresolvedRecursiveGlobIsNamedAsOneAndSkipsVendoredDirectories(t *testing.T) {
	t.Parallel()
	rep := scanOf(t, map[string]string{
		"src/runtime/CMakeLists.txt": fixtureProdCMake + "file(GLOB_RECURSE G ${UNKNOWN}/*.cpp)\nfile(GLOB_RECURSE ALL ${CMAKE_SOURCE_DIR}/*.cpp)\ntarget_sources(nevr_runtime PRIVATE ${ALL})\n",
		"src/runtime/log/x.cpp":      "",
		"extern/lib/y.cpp":           "",
		fixtureFragment: "set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/log/x.cpp ${CMAKE_SOURCE_DIR}/extern/lib/y.cpp " +
			"PROPERTIES SKIP_PRECOMPILE_HEADERS ON)\n",
	})
	if !strings.Contains(strings.Join(rep.unseen, "\n"), "file(GLOB_RECURSE G)") {
		t.Fatalf("unseen = %q", rep.unseen)
	}
	if len(rep.violations) != 1 || strings.Contains(rep.violations[0], "extern/lib") {
		t.Fatalf("violations = %q (a recursive glob does not enter extern)", rep.violations)
	}
}
