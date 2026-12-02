package main

import (
	"flag"
	"fmt"
	"io"
	"path"
	"regexp"
	"sort"
	"strings"
)

// naming.go holds the naming rules of docs/standards/naming.md as checks, so a name that breaks the standard fails the
// gate with its file and its line instead of living in prose. The ADR-rule audit (catalog.go) answers "does this code
// keep its ADRs"; this pass answers "is this name one the standard allows". It reads each surface the standard's table
// gives a mechanical rule: the code, the config readers, the tracked paths, and the CMake files, on every tree the
// rules name, not only C and C++.
//
//	standards-audit naming -rev <rev> [-repo <dir>]
//
// It prints one line per violation, "<rule> <file>:<line>: <the offending line>", then a count line, and exits 1 when
// there is one. Exit 0 is the tree passing; 2 is a bad flag or an unreadable input.
//
// The rules, and the line each one comes from:
//
//	naming:flat-config-key  docs/standards/naming.md "A flat config key ... carries the `nevr_` prefix" and its table
//	                        row "Flat config key | `nevr_<snake_case>`"
//	naming:combat-key       the same two lines, plus the inherited names (the inheritedNames table below) a native name MUST NOT
//	                        reuse, and the component-name rule's prohibited abbreviations (`snd`, `inst`, `wd`, `ctx`,
//	                        `particle_renderer`): a key is snake_case, is not inherited, and is not a shortened word
//	naming:export           the table's "DLL export | `NEVR_<Verb><Noun>`", "Published C ABI ... never `Nvr*`", and an
//	                        `NEVR_MODULE_API` export without the `NEVR_` prefix (naming.md's "Names in the tree that are
//	                        not models")
//	naming:spelling         "Those three are the only spellings of the project name in an identifier" (the table's three
//	                        cases): nEVR, NeVR, NEvR and NevR are anti-patterns in an identifier
//	naming:file             the table's "Directory, source file | lower case, whole words joined by `_`" for a file's name
//	naming:directory        the same row for a directory's name (a Go command, a vcpkg overlay port and mutants.d keep their names)
//	naming:namespace        the table's "Namespace | `nevr` or `nevr_<area>`" (the game's, a dependency's and a protocol package's roots keep their own)
//	naming:cmake-target     the table's "CMake target | `nevr_<name>`"

// reUsingDeprecatedAlias matches the SDK's deprecated alias form, `using NvrX [[deprecated("use NevrX")]] = NevrX;`.
var reUsingDeprecatedAlias = regexp.MustCompile(`\busing\s+(Nvr\w+)\s+\[\[deprecated\("use (Nevr\w+)"\)\]\]\s*=`)

// reDeprecatedFunction matches the one deprecated forwarding function, `[[deprecated("use NevrX")]] constexpr bool NvrX(`.
var reDeprecatedFunction = regexp.MustCompile(`\[\[deprecated\("use (Nevr\w+)"\)\]\].*\b(Nvr\w+)\s*\(`)

// isDeprecatedNvrAlias reports whether a line is the deprecated Nvr spelling of a Nevr name, which ADR 0043 decision 2
// keeps and the coordinator's exemption names: a `using NvrX [[deprecated("use NevrX")]] = NevrX;` alias, or a deprecated
// function whose Nvr name is the Nevr name with the old prefix. Anything else that spells Nvr is a finding.
func isDeprecatedNvrAlias(code string) bool {
	if m := reUsingDeprecatedAlias.FindStringSubmatch(code); m != nil {
		return m[2] == "Nevr"+strings.TrimPrefix(m[1], "Nvr")
	}
	if m := reDeprecatedFunction.FindStringSubmatch(code); m != nil {
		return m[1] == "Nevr"+strings.TrimPrefix(m[2], "Nvr")
	}
	return false
}

// namingExemptions counts what a naming pass did not report because the standard exempts it. It is reported beside the
// finding count, never folded into it: a class the standard exempts must not look like a rename that happened.
type namingExemptions struct {
	exports      int // ADR 0043 decision 2's deprecated Nvr aliases and the one forwarding function
	flat         int // naming.md:266, a flat config key without the nevr_ prefix
	cmakeTargets int // naming.md:263-265's four targets and :285's test executables
	testPaths    int // naming.md:285, a source file under a test path
}

// exemptTargetNames are the CMake targets naming.md:263-265 keeps, because each is the name of a file users touch or of a
// third party: the launcher, the OVR stub DLL, the Quest loader library and the crash reporter.
var exemptTargetNames = map[string]bool{
	"echovr_server":      true,
	"LibOVRPlatform64_1": true,
	"ovrplatformloader":  true,
	"breakpad_client":    true,
}

// isTestTarget reports whether a CMake target is a test executable, which naming.md:285 puts out of the count: `test_<name>`
// or `<name>_test`.
func isTestTarget(name string) bool {
	return strings.HasPrefix(name, "test_") || strings.HasSuffix(name, "_test")
}

// inheritedName is one name the tree took from he_is_the_cat's EchoCombat, with the surface it lives on and where it came
// from. The record is code, so it is reviewed and tested with the rule and cannot be re-inherited by editing the tree;
// the rename unit deletes an entry when the name goes.
type inheritedName struct {
	Name   string
	Kind   string
	Origin string
}

// inheritedNames is the record. `capture` is in it with the basis that no reader and no combat key uses it today, so a
// key of that name added later is caught; the other twelve are the keys src/core/nevr_config.cpp's combat list holds.
var inheritedNames = []inheritedName{
	{Name: "capture", Kind: "config-key", Origin: "listed in the inherited-key set; no combat key of this name exists in src/core/nevr_config.cpp KnownSections or as a live key in docs/reference/example-config.yaml (only the audio section's capture_device, lines 61-64)"},
	{Name: "droneguard", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections and src/runtime/combat/combat_settings.h (#2242)"},
	{Name: "dronekill", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "dronemuzzle", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "ec", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "ec_words", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "ecfx", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "instmodel", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "meshstep", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "powerboost_stage", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "sendguard", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "shaderstep", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
	{Name: "tablestep", Kind: "config-key", Origin: "he_is_the_cat's EchoCombat, read through src/core/nevr_config.cpp KnownSections"},
}

// loadInheritedNames indexes the record by name.
func loadInheritedNames(table []inheritedName) map[string]inheritedName {
	out := make(map[string]inheritedName, len(table))
	for _, n := range table {
		out[n.Name] = n
	}
	return out
}

// Rule identifiers, printed with every finding and counted in the summary.
const (
	ruleFlatConfigKey = "naming:flat-config-key"
	ruleCombatKey     = "naming:combat-key"
	ruleExport        = "naming:export"
	ruleSpelling      = "naming:spelling"
	ruleFile          = "naming:file"
	ruleDirectory     = "naming:directory"
	ruleNamespace     = "naming:namespace"
	ruleCMakeTarget   = "naming:cmake-target"
	ruleCollide       = "naming:collide" // N-COLLIDE, naming.md "The name"
	ruleRole          = "naming:role"    // N-ROLES, naming.md "File roles"
)

// namingRules is the rule list in the order the summary counts them.
var namingRules = []string{ruleFlatConfigKey, ruleCombatKey, ruleExport, ruleSpelling, ruleFile, ruleDirectory,
	ruleNamespace, ruleCMakeTarget, ruleCollide, ruleRole}

// keptModulePrefixes are the module exports naming.md "Names in the tree that are not models" keeps without the NEVR_
// prefix: the token_auth and platform_compat modules' entry points and their siblings.
var keptModulePrefixes = []string{"token_auth_", "TokenAuth_", "platform_compat_"}

// keptModuleExport reports whether a NEVR_MODULE_API export is one the standard keeps by name.
func keptModuleExport(file, name string) bool {
	if !strings.HasPrefix(file, "src/modules/") {
		return false
	}
	for _, p := range keptModulePrefixes {
		if strings.HasPrefix(name, p) {
			return true
		}
	}
	return false
}

// normalizedName is a name with case, `_` and `-` ignored: two names of one directory equal under it read as one another's typo.
func normalizedName(s string) string {
	return strings.NewReplacer("_", "", "-", "").Replace(strings.ToLower(s))
}

// collideFindings reports each directory where two different names are equal once normalized (N-COLLIDE, naming.md "The
// name" and "What checks it"): the children of one directory are its files (by stem) and its subdirectories. Two files
// that share a stem and differ in extension are one name, so they do not pair. The paths are every non-test file of the
// checked trees; the directories are derived from them.
func collideFindings(paths []string) []namingFinding {
	type child struct{ parent, raw string }
	seenChild := map[child]bool{}
	var children []child
	add := func(c child) {
		if !seenChild[c] {
			seenChild[c] = true
			children = append(children, c)
		}
	}
	for _, p := range paths {
		ext := path.Ext(p)
		add(child{path.Dir(p), strings.TrimSuffix(path.Base(p), ext)})
		for d := path.Dir(p); d != "." && d != "/" && d != ""; d = path.Dir(d) {
			add(child{path.Dir(d), path.Base(d)})
		}
	}
	type group struct {
		raws  map[string]bool
		order []string
	}
	groups := map[string]*group{}
	var keys []string
	for _, c := range children {
		key := c.parent + "\x00" + normalizedName(c.raw)
		g, ok := groups[key]
		if !ok {
			g = &group{raws: map[string]bool{}}
			groups[key] = g
			keys = append(keys, key)
		}
		if !g.raws[c.raw] {
			g.raws[c.raw] = true
			g.order = append(g.order, c.raw)
		}
	}
	var out []namingFinding
	for _, key := range keys {
		g := groups[key]
		if len(g.raws) < 2 {
			continue
		}
		dir := strings.SplitN(key, "\x00", 2)[0]
		out = append(out, namingFinding{Rule: ruleCollide, File: dir, Line: 1, Subject: strings.Join(g.order, " / "),
			Evidence: dir, Want: "two names in one directory are not equal once case, _ and - are ignored"})
	}
	return out
}

// platformWords are the words a stem may not carry after its first word (naming.md "File roles").
var platformWords = map[string]bool{"quest": true, "win": true, "pc": true, "android": true}

// roleFindings checks one source file's stem against the role rules (N-ROLES): no `_core` ending, and no platform word
// after the first word. The test_<stem> form is not here: the audit reads no test path (naming.md "What checks it").
func roleFindings(p string) []namingFinding {
	stem := strings.TrimSuffix(path.Base(p), path.Ext(p))
	var why string
	words := strings.Split(stem, "_")
	switch {
	case strings.HasSuffix(stem, "_core"):
		why = "a stem does not end in _core (the decisions are _rules.h, the platform half is the bare name)"
	default:
		for _, w := range words[min(1, len(words)):] {
			if platformWords[w] {
				why = "a stem has no platform word (quest, win, pc, android) after its first word"
				break
			}
		}
	}
	if why == "" {
		return nil
	}
	return []namingFinding{{Rule: ruleRole, File: p, Line: 1, Evidence: path.Base(p), Subject: stem, Want: why}}
}

// namingFinding is one violation: the rule, where it is, the name it is about, and the line as written. Subject is the
// offending name (a config key, a target, an export), empty for a finding about a whole line or a file's name.
type namingFinding struct {
	Rule     string
	File     string
	Line     int
	Subject  string
	Evidence string
	Want     string
}

// The name shapes the standard gives, as regular expressions over the name alone.

var (
	// reFlatKey is `nevr_<snake_case>`: the prefix, then whole lower-case words joined by `_`.
	reFlatKey = regexp.MustCompile(`^nevr_[a-z0-9]+(_[a-z0-9]+)*$`)
	// reSnake is a whole-word name: lower-case words joined by `_`.
	reSnake = regexp.MustCompile(`^[a-z0-9]+(_[a-z0-9]+)*$`)
	// reMacroName and reExportName are the two shapes a `NEVR_` name may take: a macro is `NEVR_<NAME>` (capitals,
	// digits and underscores), a DLL export is `NEVR_<Verb><Noun>` (a PascalCase phrase with no underscore).
	reMacroName  = regexp.MustCompile(`^[A-Z0-9_]+$`)
	reExportName = regexp.MustCompile(`^[A-Z][A-Za-z0-9]*$`)
	// reLegacyABI is the `Nvr` prefix (no `e`): the published plugin and module ABI's legacy spelling, which naming.md
	// says a name is never.
	reLegacyABI = regexp.MustCompile(`\bNvr[A-Z0-9][A-Za-z0-9_]*`)
	// reBadSpelling is the mixed-case spellings the standard names as anti-patterns in an identifier.
	reBadSpelling = regexp.MustCompile(`\b(?:nEVR|NeVR|NEvR|NevR)[A-Za-z0-9_]*`)
	// reFLatMapRow is one string pair of the flat map: the flat key and the YAML path it reads.
	reFlatMapRow = regexp.MustCompile(`^\s*\{"([^"]+)",\s*"([^"]+)"\},?`)
	// reQuoted finds the quoted tokens of a list on one line.
	reQuoted = regexp.MustCompile(`"([^"]+)"`)
	// reCMakeTarget finds a literal target name in add_library or add_executable.
	reCMakeTarget = regexp.MustCompile(`^\s*add_(?:library|executable)\(\s*([A-Za-z0-9_:-]+)`)
	// reSourceName is a source file's name the file rule checks, and reDirName a directory's name.
	reSourceName = regexp.MustCompile(`^[a-z0-9]+(_[a-z0-9]+)*(\.[a-z0-9]+)+$`)
	reDirName    = regexp.MustCompile(`^[a-z0-9]+(_[a-z0-9]+)*$`)
	// reModuleExport finds an `NEVR_MODULE_API` export declaration's name, the one surface an export without the
	// `NEVR_` prefix shows on (tools/naming_inventory.py's `exports_without_prefix` reads the same line).
	reModuleExport = regexp.MustCompile(`NEVR_MODULE_API\s+[^;(]*?\b([A-Za-z_][A-Za-z0-9_]*)\s*\(`)
	// reNamespaceOpen finds a namespace definition and its name, `nevr` or `a::b`; an alias (`namespace x = y;`) and a
	// forward declaration have no `{`, so neither matches.
	reNamespaceOpen = regexp.MustCompile(`^\s*namespace\s+([A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_][A-Za-z0-9_]*)*)\s*\{`)
)

// exactFileNames are the names a tool reads by exact spelling, which the file rule does not hold: Python finds a
// package's __init__.py and a script's __main__.py by those names, and pytest finds conftest.py.
var exactFileNames = map[string]bool{"__init__.py": true, "__main__.py": true, "conftest.py": true}

// sourceNameExts are the file kinds the file rule reads. Shell scripts are left out on purpose: a script's name is
// checked by no rule yet, and a rule that guessed would flag names the standard does not decide.
var sourceNameExts = map[string]bool{".c": true, ".cc": true, ".cpp": true, ".h": true, ".hpp": true, ".inc": true,
	".go": true, ".py": true, ".rs": true, ".lua": true}

// Trees whose files and code the naming rules read. A path outside them (docs, scripts, build output) is read by no
// code rule; the documents keep their own rules (naming.md's Markdown row).
var namingCodeRoots = []string{"src", "sdk", "tools", "installer"}

// treeFiles is the tree at the rev being checked: every tracked file with its blob id, read once.
type treeFiles struct {
	repo    repo
	entries []blobEntry
	byPath  map[string]blobEntry
}

// loadTree lists the tree at rev and reads the blobs the rules need in one git cat-file batch.
func loadTree(r repo, rev string, wanted func(string) bool) (treeFiles, map[string][]byte, error) {
	entries, err := r.lsTree(rev)
	if err != nil {
		return treeFiles{}, nil, err
	}
	var wantedEntries []blobEntry
	seen := map[string]bool{}
	var ids []string
	for _, e := range entries {
		if !wanted(e.path) || seen[e.blob] {
			continue
		}
		seen[e.blob] = true
		wantedEntries = append(wantedEntries, e)
		ids = append(ids, e.blob)
	}
	blobs, err := r.readBlobs(ids)
	if err != nil {
		return treeFiles{}, nil, err
	}
	return treeFiles{repo: r, entries: entries, byPath: indexByPath(entries)}, blobs, nil
}

// indexByPath maps each path to its entry.
func indexByPath(entries []blobEntry) map[string]blobEntry {
	out := make(map[string]blobEntry, len(entries))
	for _, e := range entries {
		out[e.path] = e
	}
	return out
}

// underRoot reports whether p is one of the code roots or below one.
func underRoot(p string) bool {
	for _, root := range namingCodeRoots {
		if p == root || strings.HasPrefix(p, root+"/") {
			return true
		}
	}
	return false
}

// wantedForNaming reports whether the naming pass reads a path's contents.
func wantedForNaming(p string) bool {
	base := path.Base(p)
	switch {
	case p == flatMapPath, p == knownSectionsPath:
		return true
	case base == "CMakeLists.txt" || strings.HasSuffix(p, ".cmake"):
		return true
	case underRoot(p) && sourceNameExts[path.Ext(p)]:
		return true
	}
	return false
}

// The two files the config-key rules read; both are the readers' own declarations, never a document.
const (
	flatMapPath       = "src/runtime/lifecycle/service_map.cpp"
	knownSectionsPath = "src/core/nevr_config.cpp"
)

// namingFindings applies every naming rule to the tree at rev.
func namingFindings(r repo, rev string) ([]namingFinding, namingExemptions, error) {
	inherited := loadInheritedNames(inheritedNames)
	tree, blobs, err := loadTree(r, rev, wantedForNaming)
	if err != nil {
		return nil, namingExemptions{}, err
	}
	var out []namingFinding
	var skipped namingExemptions
	add := func(fs ...namingFinding) { out = append(out, fs...) }

	if e, ok := tree.byPath[flatMapPath]; ok {
		fs, n := flatKeyFindings(flatMapPath, blobs[e.blob])
		add(fs...)
		skipped.flat += n
	}
	if e, ok := tree.byPath[knownSectionsPath]; ok {
		add(combatKeyFindings(knownSectionsPath, blobs[e.blob], inherited)...)
	}
	for _, e := range tree.entries {
		base := path.Base(e.path)
		if base == "CMakeLists.txt" || strings.HasSuffix(e.path, ".cmake") {
			fs, n := cmakeTargetFindings(e.path, blobs[e.blob])
			add(fs...)
			skipped.cmakeTargets += n
		}
		if !underRoot(e.path) || !sourceNameExts[path.Ext(e.path)] {
			continue
		}
		if isTestPath(e.path) {
			// naming.md:285: the check reads no test path, so a test's own file name and code are not in its count.
			skipped.testPaths++
			continue
		}
		add(fileFindings(e.path)...)
		switch path.Ext(e.path) {
		case ".h", ".hpp", ".cpp", ".cc", ".c", ".inc":
			// A test names the legacy ABI on purpose (a test that the deprecated aliases still resolve), so the code
			// rules read the product's code, as the ADR-rule scan does; the file rules still read a test's own name.
			fs, n := codeNamingFindings(e.path, blobs[e.blob])
			add(fs...)
			skipped.exports += n
			add(namespaceFindings(lex(e.path, blobs[e.blob]))...)
		}
	}
	add(directoryFindings(tree.entries)...)
	var allPaths []string // every non-test file under the checked trees: N-COLLIDE covers directories too
	for _, e := range tree.entries {
		if underRoot(e.path) && !isTestPath(e.path) {
			allPaths = append(allPaths, e.path)
		}
	}
	for _, e := range tree.entries {
		// naming.md "What checks it": N-ROLES is under src/, for every file there, not only the source kinds.
		if strings.HasPrefix(e.path, "src/") && !isTestPath(e.path) {
			add(roleFindings(e.path)...)
		}
	}
	add(collideFindings(allPaths)...)
	sort.SliceStable(out, func(i, j int) bool {
		if out[i].File != out[j].File {
			return out[i].File < out[j].File
		}
		if out[i].Line != out[j].Line {
			return out[i].Line < out[j].Line
		}
		return out[i].Rule < out[j].Rule
	})
	return out, skipped, nil
}

// flatKeyFindings checks every row of the flat key map's left column against `nevr_<snake_case>`.
func flatKeyFindings(file string, text []byte) ([]namingFinding, int) {
	lines := strings.Split(strings.ReplaceAll(string(text), "\r\n", "\n"), "\n")
	start, end := initializerRange(lines, "FlatKeyMap()", "kMap = {")
	if start < 0 {
		return nil, 0
	}
	var out []namingFinding
	exempt := 0
	for i := start; i < end; i++ {
		m := reFlatMapRow.FindStringSubmatch(lines[i])
		if m == nil {
			continue
		}
		key := m[1]
		if !strings.HasPrefix(key, "nevr_") {
			exempt++ // naming.md:266, a flat config key without the prefix is a name users write in their config file
			continue
		}
		if reFlatKey.MatchString(key) {
			continue
		}
		out = append(out, namingFinding{Rule: ruleFlatConfigKey, File: file, Line: i + 1, Subject: key,
			Evidence: strings.TrimSpace(lines[i]), Want: "nevr_<snake_case> (a flat config key the runtime owns)"})
	}
	return out, exempt
}

// validNEVRName reports whether a `NEVR_` name is one of the two shapes the standard allows: a macro's all-capitals
// name, or an export's PascalCase verb phrase.
func validNEVRName(name string) bool {
	rest, ok := strings.CutPrefix(name, "NEVR_")
	if !ok || rest == "" {
		return false
	}
	return reMacroName.MatchString(rest) || reExportName.MatchString(rest)
}

// initializerRange finds the body of a map or set initializer: the line that holds decl and open, then every line up to
// the first one that starts with "}" (the initializer's close). start is -1 when decl is not in the file.
func initializerRange(lines []string, decl, open string) (start, end int) {
	for i, l := range lines {
		if !strings.Contains(l, decl) {
			continue
		}
		for j := i; j < len(lines); j++ {
			if !strings.Contains(lines[j], open) {
				continue
			}
			for k := j; k < len(lines); k++ {
				if strings.HasPrefix(strings.TrimSpace(lines[k]), "}") {
					return j, k
				}
			}
			return j, len(lines)
		}
		return -1, -1
	}
	return -1, -1
}

// prohibitedAbbreviations is the list docs/standards/naming.md's component-name rule names as words a name MUST NOT be:
// a component name is whole words, never shortened ones.
var prohibitedAbbreviations = []string{"snd", "inst", "wd", "ctx", "pfx"}

// shortenedWord returns the prohibited abbreviation a key's name carries, or "".
func shortenedWord(key string) string {
	for _, a := range prohibitedAbbreviations {
		if strings.Contains(key, a) {
			return a
		}
	}
	return ""
}

// combatKeyFindings checks the combat section's key list: each key is snake_case, is not a name the tree inherited, and
// carries no prohibited abbreviation.
func combatKeyFindings(file string, text []byte, inherited map[string]inheritedName) []namingFinding {
	lines := strings.Split(strings.ReplaceAll(string(text), "\r\n", "\n"), "\n")
	start, end := initializerRange(lines, "KnownSections()", `{"combat", {`)
	if start < 0 {
		return nil
	}
	// The first line of the combat list holds the section name and its first keys; the section name is not a key.
	first := true
	var out []namingFinding
	for i := start; i < end; i++ {
		line := lines[i]
		if j := strings.Index(line, "//"); j >= 0 {
			line = line[:j]
		}
		for _, m := range reQuoted.FindAllStringSubmatch(line, -1) {
			key := m[1]
			if first {
				first = false
				if key == "combat" {
					continue
				}
			}
			why := ""
			switch {
			case inherited[key].Name != "":
				why = fmt.Sprintf("the name is inherited from he_is_the_cat's EchoCombat and is no model (%s)", inherited[key].Origin)
			case !reSnake.MatchString(key):
				why = "a key is lower-case whole words joined by _"
			default:
				if a := shortenedWord(key); a != "" {
					why = fmt.Sprintf("a component name MUST NOT shorten a word: %s (docs/standards/naming.md, Component names)", a)
				}
			}
			if why == "" {
				continue
			}
			out = append(out, namingFinding{Rule: ruleCombatKey, File: file, Line: i + 1, Subject: key,
				Evidence: strings.TrimSpace(lines[i]), Want: why})
		}
	}
	return out
}

// codeNamingFindings applies the export and spelling rules to one code file, on its code only: comments and the
// contents of string and character literals are blanked first, so a name mentioned in prose is not a name.
func codeNamingFindings(file string, text []byte) ([]namingFinding, int) {
	src := lex(file, text)
	var out []namingFinding
	exempt := 0
	for i, code := range src.code {
		evidence := strings.TrimSpace(src.raw[i])
		if isDeprecatedNvrAlias(src.raw[i]) {
			exempt++ // ADR 0043 decision 2: the deprecated alias of the Nevr name, which both loaders still accept
			continue
		}
		for _, m := range reLegacyABI.FindAllString(code, -1) {
			out = append(out, namingFinding{Rule: ruleExport, File: file, Line: i + 1, Subject: m, Evidence: evidence,
				Want: "the published C ABI is Nevr*, never Nvr*"})
		}
		if m := reLegacyABI.FindString(code); m != "" {
			continue // the Nvr word is already the finding; do not report it twice for one line
		}
		for _, m := range reBadSpelling.FindAllString(code, -1) {
			out = append(out, namingFinding{Rule: ruleSpelling, File: file, Line: i + 1, Subject: m, Evidence: evidence,
				Want: "the project name in an identifier is NEVR, Nevr or nevr"})
		}
	}
	for i, code := range src.code {
		// The macro's own definition names the macro, not an export. tools/naming_inventory.py skips the same lines.
		if strings.HasPrefix(strings.TrimSpace(code), "#") {
			continue
		}
		m := reModuleExport.FindStringSubmatch(code)
		if m == nil || strings.HasPrefix(m[1], "NEVR_") {
			continue
		}
		if keptModuleExport(file, m[1]) {
			exempt++ // naming.md "Names in the tree that are not models": the token_auth and platform_compat exports are kept
			continue
		}
		out = append(out, namingFinding{Rule: ruleExport, File: file, Line: i + 1, Subject: m[1],
			Evidence: strings.TrimSpace(src.raw[i]), Want: "a DLL export other DLLs may resolve by name is NEVR_<Verb><Noun>"})
	}
	for _, decl := range exportDecls(src) {
		if validNEVRName(decl.name) || reLegacyABI.MatchString(decl.name) {
			continue
		}
		out = append(out, namingFinding{Rule: ruleExport, File: file, Line: decl.line, Subject: decl.name, Evidence: decl.evidence,
			Want: "a DLL export is NEVR_<Verb><Noun>"})
	}
	return out, exempt
}

// exportDecl is one `NEVR_` name declared in code, with the line it is declared on.
type exportDecl struct {
	name     string
	line     int
	evidence string
}

// reExportDecl finds a NEVR_ name that code declares: the name stands alone, so a macro used inside a longer
// identifier is not one.
var reExportDecl = regexp.MustCompile(`\b(NEVR_[A-Za-z0-9_]+)\b`)

// exportDecls collects the NEVR_ names a file's code declares.
func exportDecls(src source) []exportDecl {
	var out []exportDecl
	for i, line := range src.code {
		for _, m := range reExportDecl.FindAllStringSubmatch(line, -1) {
			out = append(out, exportDecl{name: m[1], line: i + 1, evidence: strings.TrimSpace(src.raw[i])})
		}
	}
	return out
}

// thirdPartyNamespaceRoots are the namespace roots the tree keeps in the spelling the game, a dependency or a generated protocol
// header gives them (naming.md:51, "Names that belong to the game or to third parties ... keep their own spelling"): the game's,
// ixwebsocket's, and the BSR protobuf packages'. A root is added here when the tree takes a new dependency or protocol package.
var thirdPartyNamespaceRoots = map[string]bool{
	"EchoVR":      true,
	"NRadEngine":  true,
	"ix":          true,
	"gameservice": true,
	"telemetry":   true,
}

// allowedNamespaceRoot reports whether a namespace's root component is one the standard allows: nevr, nevr_<area>, or a
// name that belongs to the game (EchoVR, NRadEngine), the standard library, or a third party whose spelling the tree
// keeps (naming.md:51).
func allowedNamespaceRoot(root string) bool {
	switch root {
	case "nevr", "std":
		return true
	}
	if thirdPartyNamespaceRoots[root] {
		return true
	}
	return strings.HasPrefix(root, "nevr_") && reSnake.MatchString(root)
}

// namespaceFindings flags a namespace defined at a file's root whose name is not one the standard allows. A namespace
// nested inside an allowed one (namespace detail inside namespace nevr) takes its root's name and is not re-judged.
func namespaceFindings(src source) []namingFinding {
	type open struct {
		root  string
		depth int
	}
	var stack []open
	depth := 0
	var out []namingFinding
	for i, line := range src.code {
		if m := reNamespaceOpen.FindStringSubmatch(line); m != nil {
			name := m[1]
			root := name
			if len(stack) > 0 {
				root = stack[len(stack)-1].root
			} else {
				root = strings.SplitN(name, "::", 2)[0]
				if !allowedNamespaceRoot(root) {
					out = append(out, namingFinding{Rule: ruleNamespace, File: src.path, Line: i + 1, Subject: name,
						Evidence: strings.TrimSpace(src.raw[i]),
						Want:     "a namespace is nevr or nevr_<area> (the game's and a third party's own names keep their spelling)"})
				}
			}
			stack = append(stack, open{root: root, depth: depth})
		}
		depth += strings.Count(line, "{") - strings.Count(line, "}")
		for len(stack) > 0 && depth <= stack[len(stack)-1].depth {
			stack = stack[:len(stack)-1]
		}
	}
	return out
}

// exemptDirectory reports whether a directory keeps the name an outside thing gives it, which the standard allows
// (naming.md:200-202): a vcpkg overlay port (`src/quest/vcpkg-overlay-ports/<port>`, named as the port is), a Go command
// (`tools/cmd/<command>`, named as its binary is), and the `mutants.d` folder naming.md itself writes.
func exemptDirectory(dir string, goCommands map[string]bool) bool {
	const overlay = "src/quest/vcpkg-overlay-ports"
	if dir == overlay || path.Dir(dir) == overlay {
		return true
	}
	if path.Base(dir) == "mutants.d" {
		return true
	}
	// A Go command is `tools/cmd/<command>` itself, not a directory that happens to hold a main.go elsewhere.
	return goCommands[dir] && path.Dir(dir) == "tools/cmd"
}

// directoryFindings checks every directory with a tracked file: its name is lower case, whole words joined by `_`, but
// the two kinds the standard keeps and the `mutants.d` folder it writes.
func directoryFindings(entries []blobEntry) []namingFinding {
	goCommands := map[string]bool{}
	for _, e := range entries {
		if path.Base(e.path) == "main.go" {
			goCommands[path.Dir(e.path)] = true
		}
	}
	seen := map[string]bool{}
	var out []namingFinding
	for _, e := range entries {
		if !underRoot(e.path) {
			continue
		}
		for dir := path.Dir(e.path); dir != "." && dir != "/" && underRoot(dir); dir = path.Dir(dir) {
			if seen[dir] {
				continue
			}
			seen[dir] = true
			if exemptDirectory(dir, goCommands) {
				continue
			}
			if base := path.Base(dir); !reDirName.MatchString(base) {
				out = append(out, namingFinding{Rule: ruleDirectory, File: dir, Line: 1, Subject: base, Evidence: dir,
					Want: "a directory's name is lower case, whole words joined by _"})
			}
		}
	}
	return out
}

// fileFindings checks one tracked file's own name: lower case, whole words joined by `_`.
func fileFindings(p string) []namingFinding {
	base := path.Base(p)
	if reSourceName.MatchString(base) || exactFileNames[base] {
		return nil
	}
	return []namingFinding{{Rule: ruleFile, File: p, Line: 1, Evidence: base,
		Want: "a source file's name is lower case, whole words joined by _"}}
}

// cmakeTargetFindings checks every literal target name: a CMake target is nevr_<name>.
func cmakeTargetFindings(file string, text []byte) ([]namingFinding, int) {
	lines := strings.Split(strings.ReplaceAll(string(text), "\r\n", "\n"), "\n")
	var out []namingFinding
	exempt := 0
	for i, line := range lines {
		if j := strings.Index(line, "#"); j >= 0 {
			line = line[:j]
		}
		m := reCMakeTarget.FindStringSubmatch(line)
		if m == nil {
			continue
		}
		if strings.HasPrefix(m[1], "nevr_") || strings.HasPrefix(m[1], "nevr::") {
			continue
		}
		if isTestPath(file) || isTestTarget(m[1]) || exemptTargetNames[m[1]] {
			exempt++ // naming.md:263-265 names the four targets; :285 puts every test path out of the count
			continue
		}
		out = append(out, namingFinding{Rule: ruleCMakeTarget, File: file, Line: i + 1, Subject: m[1],
			Evidence: strings.TrimSpace(lines[i]), Want: "a CMake target is nevr_<name>"})
	}
	return out, exempt
}

// cmdNaming is the naming subcommand: the rules over the tree at -rev, one line per violation, exit 1 when there is
// one. It is the check a gate runs; a tree that passes prints its counts and exits 0.
func cmdNaming(args []string, stdout, stderr io.Writer) int {
	fl := flag.NewFlagSet("standards-audit naming", flag.ContinueOnError)
	fl.SetOutput(stderr)
	rev := fl.String("rev", "HEAD", "the commit to check")
	dir := fl.String("repo", ".", "the repository")
	if err := fl.Parse(args); err != nil {
		return exitUsage
	}
	r := repo{dir: *dir}
	full, err := r.resolve(*rev)
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit naming: %v\n", err)
		return exitUsage
	}
	findings, skipped, err := namingFindings(r, full)
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit naming: %v\n", err)
		return exitUsage
	}
	for _, f := range findings {
		subject := ""
		if f.Subject != "" {
			subject = " " + f.Subject
		}
		fmt.Fprintf(stdout, "%s %s:%d:%s %s\n", f.Rule, f.File, f.Line, subject, f.Evidence)
		fmt.Fprintf(stdout, "  want: %s\n", f.Want)
	}
	counts := map[string]int{}
	for _, f := range findings {
		counts[f.Rule]++
	}
	var parts []string
	for _, rule := range namingRules {
		if counts[rule] > 0 {
			parts = append(parts, fmt.Sprintf("%s=%d", strings.TrimPrefix(rule, "naming:"), counts[rule]))
		}
	}
	exempt := skipped.exports + skipped.flat + skipped.cmakeTargets
	line := fmt.Sprintf("exempt=%d", exempt)
	if exempt > 0 {
		line += fmt.Sprintf(" (export=%d flat=%d cmake-target=%d)", skipped.exports, skipped.flat, skipped.cmakeTargets)
	}
	if skipped.testPaths > 0 {
		line += fmt.Sprintf(" test-path-skipped=%d", skipped.testPaths)
	}
	fmt.Fprintf(stdout, "naming: rev=%s findings=%d %s %s\n", full[:revPrefixLen], len(findings), line, strings.Join(parts, " "))
	if len(findings) > 0 {
		return exitInvalid
	}
	return 0
}
