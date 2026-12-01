package main

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"path"
	"regexp"
	"sort"
	"strings"
)

// Tuning constants of the detectors.
const (
	idHexLen          = 16  // hex digits of a finding id after its "SA-" prefix
	evidenceMax       = 240 // bytes of a site's line kept as evidence
	prologueLookback  = 80  // lines before a ProcessMemcpy searched for the compare of its expected bytes
	headerMarkerLines = 5   // opening lines of a file or its header searched for the "not installed" marker
	definitionLookahd = 5   // lines after a wrapper's definition searched for the call it forwards to
	groupSecond       = 2   // the second capture group of a pattern
	shortSHA          = 12  // hex digits of a commit named in a basis
)

// sourceExts are the file kinds the audit reads; everything else in the scope is listed as not scanned.
var sourceExts = map[string]bool{".cpp": true, ".cc": true, ".h": true, ".hpp": true, ".inc": true}

// isTestPath reports whether p is a test, which ADR 0034, 0035 and 0038 put out of scope.
func isTestPath(p string) bool {
	base := path.Base(p)
	return strings.Contains("/"+p, "/tests/") || strings.Contains("/"+p, "/test/") ||
		strings.Contains(base, "_test.") || strings.HasPrefix(base, "test_")
}

// rePCHook's calls take, at a real site, the address of the saved original (`&(PVOID &)Real_X`, `&g_real`) as their
// first argument. A call whose first argument is not an address (`real`, `h->original`) is a wrapper forwarding its own
// parameter, and its callers are the sites. MH_CreateHook and nevr_hooking::Attach (reRawHook; the old `Hooking::` spelling
// is matched too, for a tree that has not been renamed) take the target itself; a
// function that only forwards its own parameter to one of them is a wrapper too (rawWrappers).
var (
	rePCHook       = regexp.MustCompile(`\b(DetourAttach|AttachTracked|PatchDetour)\s*\(\s*(&?)`)
	reRawHook      = regexp.MustCompile(`\b(MH_CreateHook|Hooking::Attach|nevr_hooking::Attach)\s*\(\s*([A-Za-z_]\w*\b)?`)
	reOutsideHook  = regexp.MustCompile(`\b(InstallImportHook|InstallChainedImportHook|SwapWord|got_swap)\s*\(`)
	reQuestHook    = regexp.MustCompile(`\b(InstallOne|InstallThunk)\s*<|\bInstallAsmEntry\s*\(`)
	reObserver     = regexp.MustCompile(`\bnevr_\w+::(Install\w*Observer|Set\w*Filter)\s*\(`)
	reObserverOff  = regexp.MustCompile(`\bnevr_\w+::(Install\w*Observer|Set\w*Filter)\s*\([^;]*\bnullptr\s*\)`) // removes it
	reShim         = regexp.MustCompile(`^\s*#\s*define\s+DetourAttach\b`)
	reDefine       = regexp.MustCompile(`^\s*#`)
	reTemplate     = regexp.MustCompile(`^\s*template\b`)
	reScriptTable  = regexp.MustCompile(`nevr_script_hooks::(Hook|Slot|Patch)\s+\w+\s*\[\s*\w*\s*\]\s*=\s*\{`)
	reScriptVar    = regexp.MustCompile(`nevr_script_hooks::(Hook|Slot|Patch)\s+(\w+)\s*\[[^\]]*\]\s*;`)
	reScriptReg    = regexp.MustCompile(`\bnevr_script_hooks::Register\s*\(\s*(\w+)\b`)
	reMemcpy       = regexp.MustCompile(`\bProcessMemcpy\s*\(`)
	reCheckedApply = regexp.MustCompile(`\bnevr_checked_patch::Apply\s*\(`)
	reProtect      = regexp.MustCompile(`\b(VirtualProtect|mprotect|mmap|mremap)\s*\(`)
	reCodePtrStore = regexp.MustCompile(`\*\s*\(\s*void\s*\*\s*(volatile\s*)?\*\s*\)\s*\([^;]*\)\s*=\s*\(\s*void\s*\*\s*\)`)
	reRealDecl     = regexp.MustCompile(`\bReal_(sendto|recvfrom)\s*=\s*(sendto|recvfrom)\b`)
	reRawSend      = regexp.MustCompile(`\bReal_sendto\s*\(`)
	rePassThrough  = regexp.MustCompile(`\breturn\s+Real_sendto\s*\(`)
	reThread       = regexp.MustCompile(`\bCreateThread\s*\(`)
	reGameLoopJmp  = regexp.MustCompile(`\b(setjmp|longjmp)\s*\(\s*g_gameLoopJmpBuf\b`)
	reVEH          = regexp.MustCompile(`\bAddVectoredExceptionHandler\s*\(`)
	reSocketName   = regexp.MustCompile(`(^|[^A-Za-z0-9])k?([sS]endto|[rR]ecvfrom)([^a-z0-9]|$)`)
	reLogHook      = regexp.MustCompile(`(?i)(^|[^a-z])(write_?log|log_?v?thunk|real_log|hooked_?log|log_?hook)`)
	reCatModule    = regexp.MustCompile(`(?i)\b(dronefix|drone fix|powerboost|power boost|veilnet|he_is_the_cat)\b`)
	rePlatformWhy  = regexp.MustCompile(`(?i)platform reason`)
	reReconCite    = regexp.MustCompile(`src/combat/([a-z0-9_]+)/|docs/quest/combat/([a-z0-9_]+)\.md`)
	reUnrebuilt    = regexp.MustCompile(`(?i)nearly as (he|she|they) wrote it|ported whole|taken verbatim|to be reconstructed`)
	reArgCore      = regexp.MustCompile(`[A-Za-z_]\w*(?:(?:\.|->|::)[A-Za-z_]\w*)*`)
	reRecordArg    = regexp.MustCompile(`\bnevr_hook_guard::Record\s*\(`)
	reMeasurement  = regexp.MustCompile(`(?i)calls per frame|calls_per_frame|added time per frame|µs per frame|us per frame|wrapper cost`)
	reADR0038      = regexp.MustCompile(`(?i)adr 0038`)
	rePrologueChk  = regexp.MustCompile(`\bmemcmp\s*\(|BytesMatch\s*\(|\bValidatePrologue\s*\(|\bCheck\s*\(`)
	reSlotPatch    = regexp.MustCompile(`\bPatchSlot\s*\(`)                                // the slot writer's manager store (ADR 0034 H1)
	reSlotBare     = regexp.MustCompile(`\b(Interlocked(?:Compare)?ExchangePointer)\s*\(`) // a bare store into a slot
	reSlotRetire   = regexp.MustCompile(`\bPatchSlotRetire\s*\(`)                          // the slot writer's put-back
	reGateDecl     = regexp.MustCompile(`\bconstexpr\s+bool\s+(k\w+)\s*=\s*false\b`)
	reIfdef        = regexp.MustCompile(`^\s*#\s*(ifdef|ifndef)\s+(\w+)`)
	reIfDefined    = regexp.MustCompile(`^\s*#\s*if\s+(!?)\s*defined\s*\(?\s*(\w+)\s*\)?\s*$`)
	reIfZero       = regexp.MustCompile(`^\s*#\s*if\s+0\b`)
	reIfAny        = regexp.MustCompile(`^\s*#\s*if`)
	reElse         = regexp.MustCompile(`^\s*#\s*(else|elif)\b`)
	reEndif        = regexp.MustCompile(`^\s*#\s*endif\b`)
	reAttachDef    = regexp.MustCompile(`\bAttachTracked\s*\([^)]*\)\s*\{`)
	reFuncName     = regexp.MustCompile(`(\w+)\s*\(`)
	reScopeOpener  = regexp.MustCompile(`^(namespace|extern|class|struct|union|enum)\b`)
	reNotInstalled = "Not installed in this build"
)

// ownMacroPrefixes are the macro prefixes this repo defines itself. Only a guard on one of these is judged: a macro of
// a compiler, a platform or a library is defined where the audit cannot see, so its branch is never called dead.
var ownMacroPrefixes = []string{"NEVR_", "ECHOCOMBAT_"}

// commitFacts is what the audit reads of the commit that last changed a site's line.
type commitFacts struct {
	sha     string
	message string
	after   bool // the commit descends from the first commit of ADR 0038
}

// short is a commit's abbreviated id for a basis.
func (c commitFacts) short() string {
	if len(c.sha) > shortSHA {
		return c.sha[:shortSHA]
	}
	return c.sha
}

// site is one place a detector decided a rule. A site whose verdict rests on its commit carries decide instead of a
// verdict; decide returns "" for a site the rule does not cover (a line older than the rule).
type site struct {
	rule, file string
	line       int // 0-based
	verdict    string
	basis      string
	decide     func(commitFacts) (string, string)
}

// tree is the scope as the detectors see it: every scanned file, and the facts that span files.
type tree struct {
	files      map[string]source
	order      []string
	undefined  map[string]bool // own macros no build file or source defines
	shim       string          // the file that maps DetourAttach to PatchDetour, or ""
	slotWriter string          // the file that writes script slots, or "" when the rev has none
	slotPatch  bool            // whether the slot writer stores a slot through PatchSlot (ADR 0034 H1)
	slotBare   string          // the slot writer's first bare store ("<name> at <file>:<line>"), or ""
	slotRetire bool            // whether the slot writer puts a slot back through PatchSlotRetire
	facts      map[string]fileFacts
}

// sibling returns the other half of a .cpp/.h pair, if it is in the scope.
func (t *tree) sibling(p string) (source, bool) {
	ext := path.Ext(p)
	stem := strings.TrimSuffix(p, ext)
	for _, e := range []string{".h", ".cpp", ".hpp", ".cc"} {
		if e == ext {
			continue
		}
		if s, ok := t.files[stem+e]; ok {
			return s, true
		}
	}
	return source{}, false
}

// rawText is a file's raw text joined with its sibling's: comments are where a file cites its reconstruction.
func (t *tree) rawText(p string) string {
	text := strings.Join(t.files[p].raw, "\n")
	if s, ok := t.sibling(p); ok {
		text += "\n" + strings.Join(s.raw, "\n")
	}
	return text
}

// codeText is a file's code with comments stripped.
func codeText(s source) string { return strings.Join(s.code, "\n") }

// slotWriterPath writes the slots of the script-hook tables. It is read at the audited rev whether or not the scope
// holds it, so a slot row's verdict does not depend on the scope chosen.
const slotWriterPath = "src/runtime/hook/script_hooks.cpp"

// buildTree computes the cross-file facts: the shim, the slot writer, and the own macros nothing defines. writer is
// the slot writer's text at the rev, or nil when the rev has no such file.
func buildTree(files map[string]source, order []string, undefined map[string]bool, writer []byte) *tree {
	t := &tree{files: files, order: order, undefined: undefined, facts: map[string]fileFacts{}}
	for _, p := range order {
		s := files[p]
		for _, c := range s.code {
			if reShim.MatchString(c) {
				if sib, ok := t.sibling(p); ok && strings.Contains(codeText(sib), "PatchDetour(") {
					t.shim = p
				}
			}
		}
	}
	if writer != nil {
		w := lex(slotWriterPath, writer)
		t.slotWriter = slotWriterPath
		t.slotPatch = reSlotPatch.MatchString(codeText(w))
		t.slotRetire = reSlotRetire.MatchString(codeText(w))
		for i, c := range w.code {
			if m := reSlotBare.FindStringSubmatch(c); m != nil {
				t.slotBare = fmt.Sprintf("%s at %s:%d", m[1], slotWriterPath, i+1)
				break
			}
		}
	}
	return t
}

// opener is one open brace: the code before it (or the line before, when the brace stands alone) and its line.
type opener struct {
	text string
	line int
}

// fileFacts are the per-line facts of one file: why a line is dead, if it is, and the blocks open around it.
type fileFacts struct {
	dead     []string
	openers  [][]opener
	gates    []string
	fileDead string
}

// factsOf analyzes a file once.
func (t *tree) factsOf(p string) fileFacts {
	if f, ok := t.facts[p]; ok {
		return f
	}
	f := t.analyze(p)
	t.facts[p] = f
	return f
}

// analyze walks one file's preprocessor lines and braces.
func (t *tree) analyze(p string) fileFacts {
	s := t.files[p]
	f := fileFacts{dead: make([]string, len(s.code)), openers: make([][]opener, len(s.code))}
	for _, c := range s.code {
		if m := reGateDecl.FindStringSubmatch(c); m != nil {
			f.gates = append(f.gates, m[1])
		}
	}
	sort.Strings(f.gates)
	f.fileDead = headerMarker(s)
	if f.fileDead == "" {
		if sib, ok := t.sibling(p); ok {
			f.fileDead = headerMarker(sib)
		}
	}
	type frame struct{ dead, elseDead string }
	var stack []frame
	var braces []opener
	prev := ""
	for i, c := range s.code {
		f.openers[i] = append([]opener(nil), braces...)
		trimmed := strings.TrimSpace(c)
		switch {
		case reIfdef.MatchString(c):
			m := reIfdef.FindStringSubmatch(c)
			stack = append(stack, t.condFrame(m[1] == "ifndef", m[groupSecond]))
		case reIfDefined.MatchString(c):
			m := reIfDefined.FindStringSubmatch(c)
			stack = append(stack, t.condFrame(m[1] == "!", m[groupSecond]))
		case reIfZero.MatchString(c):
			stack = append(stack, frame{dead: "inside #if 0"})
		case reIfAny.MatchString(c):
			stack = append(stack, frame{})
		case reElse.MatchString(c):
			if n := len(stack); n > 0 {
				stack[n-1] = frame{dead: stack[n-1].elseDead}
			}
		case reEndif.MatchString(c):
			if n := len(stack); n > 0 {
				stack = stack[:n-1]
			}
		}
		for _, fr := range stack {
			if fr.dead != "" {
				f.dead[i] = fr.dead
				break
			}
		}
		if reDefine.MatchString(c) {
			continue
		}
		for j := 0; j < len(c); j++ {
			switch c[j] {
			case '{':
				text := normalized(c[:j])
				if text == "" {
					text = prev
				}
				braces = append(braces, opener{text: text, line: i})
			case '}':
				if n := len(braces); n > 0 {
					braces = braces[:n-1]
				}
			}
		}
		if trimmed != "" {
			prev = normalized(c)
		}
	}
	return f
}

// condFrame is the frame of "#ifdef m" (negated false) or "#ifndef m" (negated true).
func (t *tree) condFrame(negated bool, macro string) struct{ dead, elseDead string } {
	if !t.undefined[macro] {
		return struct{ dead, elseDead string }{}
	}
	why := fmt.Sprintf("inside #ifdef %s, which no build file or source in the tree defines", macro)
	if negated {
		return struct{ dead, elseDead string }{elseDead: why}
	}
	return struct{ dead, elseDead string }{dead: why}
}

func headerMarker(s source) string {
	for i := 0; i < len(s.raw) && i < headerMarkerLines; i++ {
		if strings.Contains(s.raw[i], reNotInstalled) {
			return "the file says \"" + reNotInstalled + "\" (" + s.path + ":" + fmt.Sprint(i+1) + ")"
		}
	}
	return ""
}

// function returns the lines [start, end] of the function around line, and its opener text: the outermost block
// that is not a namespace, linkage, class, struct, union or enum. ok is false for a line outside any function.
func (f fileFacts) function(line int) (start, end int, text string, ok bool) {
	depth := -1
	for d, o := range f.openers[line] {
		if !reScopeOpener.MatchString(o.text) {
			depth, start, text = d, o.line, o.text
			break
		}
	}
	if depth < 0 {
		return 0, 0, "", false
	}
	end = len(f.openers) - 1
	for j := line + 1; j < len(f.openers); j++ {
		if len(f.openers[j]) <= depth {
			end = j - 1
			break
		}
	}
	return start, end, text, true
}

// liveness decides live or dead for one line, and why.
func (f fileFacts) liveness(s source, line int) (string, string) {
	if f.fileDead != "" {
		return liveDead, f.fileDead
	}
	if f.dead[line] != "" {
		return liveDead, f.dead[line]
	}
	texts := []string{normalized(s.code[line])}
	for _, o := range f.openers[line] {
		texts = append(texts, o.text)
	}
	for _, g := range f.gates {
		re := regexp.MustCompile(`(^|[^!\w])` + g + `\b`)
		for _, txt := range texts {
			if re.MatchString(txt) {
				return liveDead, fmt.Sprintf("gated by %s, a constexpr bool that is false in this file", g)
			}
		}
	}
	return liveLive, "no compile-time gate found: live when its install path runs (runtime switches are not evaluated)"
}

// scan runs every detector over every file of the tree.
func (t *tree) scan() []site {
	var out []site
	for _, p := range t.order {
		out = append(out, t.scanFile(p)...)
	}
	return out
}

// recorded decides ADR 0034 H2 for a direct MinHook or nevr_hooking::Attach install, or a call of a wrapper of one: COMPLIANT
// when the installing function records with HookGuard.
func (t *tree) recorded(p string, line int, fn, target string) (string, string) {
	s := t.files[p]
	f := t.factsOf(p)
	start, end, _, ok := f.function(line)
	if !ok {
		start, end = line, line
	}
	for j := start; j <= end; j++ {
		for _, loc := range reRecordArg.FindAllStringIndex(s.code[j], -1) {
			if target != "" && firstArgCore(s.code[j], loc[1]) == target {
				return verdictCompliant, fmt.Sprintf("%s; the installing function records its target %s with HookGuard at %s:%d", fn, target, p, j+1)
			}
		}
	}
	return verdictUnverified, fn + "; the installing function records no HookGuard entry for its target " + target +
		": whether a caller records it is read in the callers"
}

// callTarget is the name in the first argument of the first call re finds in code: the target an install names.
func callTarget(code string, re *regexp.Regexp) string {
	loc := re.FindStringIndex(code)
	if loc == nil {
		return ""
	}
	open := strings.Index(code[loc[0]:], "(")
	if open < 0 {
		return ""
	}
	return firstArgCore(code, loc[0]+open+1)
}

// firstArgCore is the last name in the first argument of the call whose argument list starts at open (just after its
// "("): `reinterpret_cast<PVOID*>(&EchoVR::X)` gives EchoVR::X, `s.target` gives s.target. "" when it has none.
func firstArgCore(code string, open int) string {
	depth := 0
	end := len(code)
	for i := open; i < len(code); i++ {
		switch code[i] {
		case '(', '<':
			depth++
		case ')', '>':
			if code[i] == '>' && i > 0 && code[i-1] == '-' {
				continue // the arrow of p->x closes nothing
			}
			if depth == 0 {
				end = i
				i = len(code)
				continue
			}
			depth--
		case ',':
			if depth == 0 {
				end = i
				i = len(code)
			}
		}
	}
	names := reArgCore.FindAllString(code[open:end], -1)
	if len(names) == 0 {
		return ""
	}
	return names[len(names)-1]
}

// rawWrappers finds the file's functions that only forward their own parameter to MH_CreateHook or nevr_hooking::Attach.
// Each such call is not a site; each call of the wrapper is.
func (t *tree) rawWrappers(p string) map[string]int {
	s := t.files[p]
	f := t.factsOf(p)
	out := map[string]int{}
	for i, c := range s.code {
		m := reRawHook.FindStringSubmatch(c)
		if m == nil || m[groupSecond] == "" {
			continue
		}
		_, _, text, ok := f.function(i)
		if !ok {
			continue
		}
		name := reFuncName.FindStringSubmatch(text)
		if name == nil {
			continue
		}
		params := text[strings.Index(text, name[0])+len(name[0]):]
		if regexp.MustCompile(`\b` + regexp.QuoteMeta(m[groupSecond]) + `\b`).MatchString(params) {
			out[name[1]] = i
		}
	}
	return out
}

func (t *tree) scanFile(p string) []site {
	s := t.files[p]
	code := codeText(s)
	raw := t.rawText(p)
	manager := managerFiles[p]
	_, mechanism := mechanismFiles[p]
	stem := strings.TrimSuffix(path.Base(p), path.Ext(p))
	var out []site
	add := func(rule string, line int, verdict, basis string) {
		out = append(out, site{rule: rule, file: p, line: line, verdict: verdict, basis: basis})
	}
	later := func(rule string, line int, decide func(commitFacts) (string, string)) {
		out = append(out, site{rule: rule, file: p, line: line, decide: decide})
	}
	ownCite := ""
	for _, m := range reReconCite.FindAllStringSubmatch(raw, -1) {
		if m[1] == stem || m[groupSecond] == stem {
			ownCite = m[0]
			break
		}
	}
	unrebuilt := reUnrebuilt.FindString(raw)
	recon := func(line int) {
		later(rule0038D1, line, func(c commitFacts) (string, string) {
			switch {
			case !c.after: // decision 1 covers hooks added from the ADR on
				return "", ""
			case ownCite != "":
				return verdictCompliant, "the file cites its own reconstruction, " + ownCite
			case unrebuilt != "":
				return verdictViolates, "the file says its code is not a reconstruction (\"" + unrebuilt + "\") and cites no reconstruction of its own"
			}
			return verdictUnverified, "no reconstruction of this file is cited (src/combat/" + stem + "/, docs/quest/combat/" + stem + ".md); whether the file reads the function it hooks is read there"
		})
	}
	measurement := func(line int) {
		later(rule0038T1, line, func(c commitFacts) (string, string) {
			switch {
			case !c.after: // T1 covers patches added from the ADR on
				return "", ""
			case reMeasurement.MatchString(c.message):
				return verdictCompliant, "commit " + c.short() + ", which last changed this patch line, records a measurement"
			case reADR0038.MatchString(c.message):
				return verdictUnverified, "commit " + c.short() + " names ADR 0038 for this patch; whether its reason meets decision 4 is read in its message"
			}
			return verdictViolates, "commit " + c.short() + ", which last changed this patch line, records no ADR 0038 measurement or reason"
		})
	}
	catModule := reCatModule.FindString(raw)
	questCopy := func(line int) {
		later(ruleQuestCopy, line, func(c commitFacts) (string, string) {
			if rePlatformWhy.MatchString(c.message) {
				return verdictCompliant, "the file names the PC module " + catModule + " and commit " + c.short() + " states a platform reason"
			}
			return verdictViolates, "the file names the PC module " + catModule + "; commit " + c.short() + ", which last changed this line, states no platform reason"
		})
	}
	rawSends := false
	for _, c := range s.code {
		if reRawSend.MatchString(c) && !rePassThrough.MatchString(c) {
			rawSends = true
		}
	}
	tables := map[string]bool{}
	vars := map[string]string{}
	for _, c := range s.code {
		if m := reScriptVar.FindStringSubmatch(c); m != nil {
			vars[m[groupSecond]] = m[1]
		}
	}
	wrappers := map[string]int{}
	if !manager && !mechanism {
		wrappers = t.rawWrappers(p)
	}
	scriptRow := func(kind string, i int, basis string) {
		switch kind {
		case "Hook":
			add(rule0034H2, i, verdictCompliant, basis+": script_hooks.cpp installs it through PatchDetour (N84)")
			recon(i)
		case "Slot":
			switch {
			case t.slotWriter == "":
				add(rule0034H1, i, verdictUnverified, basis+"; "+slotWriterPath+" is not in the tree at this rev, so the code that writes the slot was not read")
			case t.slotBare != "":
				add(rule0034H1, i, verdictViolates, basis+": "+t.slotWriter+" stores a slot bare with "+t.slotBare+", a store outside the hook manager (ADR 0034 H1)")
			case !t.slotPatch:
				how := "stores no slot through PatchSlot"
				if t.slotRetire {
					how += ", and only puts a slot back through PatchSlotRetire"
				}
				add(rule0034H1, i, verdictViolates, basis+": a store into a function-pointer slot of a game script, made by "+t.slotWriter+", which "+how+", so the store is not the hook manager's (ADR 0034 H1)")
			default:
				add(rule0034H1, i, verdictCompliant, basis+": "+t.slotWriter+" stores the slot through PatchSlot, which records the slot's word with HookGuard (ADR 0034 H1 rule 1); that file has no bare Interlocked store (a plain assignment through the slot pointer is not read by text)")
			}
		case "Patch":
			add(rulePrologue, i, verdictCompliant, basis+": it carries its expected bytes; nevr_checked_patch::Apply compares them before it writes")
			measurement(i)
		}
	}
	var table string
	for i, c := range s.code {
		n := normalized(c)
		if n == "" {
			continue
		}
		// Script-hook tables written as initializers: each row is a site.
		if m := reScriptTable.FindStringSubmatch(c); m != nil {
			table = m[1]
			continue
		}
		if table != "" {
			if strings.HasPrefix(n, "};") {
				table = ""
				continue
			}
			if strings.HasPrefix(n, "{") {
				tables[table] = true
				scriptRow(table, i, "a script-hook "+strings.ToLower(table)+" row")
			}
			continue
		}
		// A table filled at run time: the Register call is the site.
		if m := reScriptReg.FindStringSubmatch(c); m != nil {
			if kind, ok := vars[m[1]]; ok {
				scriptRow(kind, i, "script-hook "+strings.ToLower(kind)+" rows built at run time and registered here")
			}
		}
		if reShim.MatchString(c) {
			if t.shim == p {
				add(rule0034H2, i, verdictCompliant, "the macro maps DetourAttach to the shim, whose .cpp installs through PatchDetour (N84)")
			} else {
				add(rule0034H2, i, verdictViolates, "a DetourAttach macro whose companion .cpp never calls PatchDetour")
			}
			continue
		}
		if reGameLoopJmp.MatchString(c) && p != crashRecovery {
			add(ruleN125, i, verdictViolates, "the game-loop jump buffer g_gameLoopJmpBuf used outside "+crashRecovery)
		}
		if reDefine.MatchString(c) {
			continue
		}
		if reVEH.MatchString(c) && p != crashRecovery {
			if strings.Contains(code, "EXCEPTION_BREAKPOINT") {
				add(ruleN82, i, verdictUnverified, "a vectored handler outside "+crashRecovery+" that names EXCEPTION_BREAKPOINT; what it returns for it is read in the handler")
			} else {
				add(ruleN82, i, verdictUnverified, "a vectored handler outside "+crashRecovery+" that never names EXCEPTION_BREAKPOINT; whether its filter passes it on is read in the handler")
			}
		}
		if !manager && reProtect.MatchString(c) {
			add(rule0034H1, i, verdictViolates, "a page-protection call outside the hook manager")
		}
		if !manager && !mechanism && reCodePtrStore.MatchString(c) {
			add(rule0034H1, i, verdictViolates, "a store of a function address into game memory outside the hook manager")
		}
		if reRealDecl.MatchString(c) {
			add(rule0051S1, i, verdictViolates, "the saved real socket function a socket hook calls")
		}
		if reRawSend.MatchString(c) && !rePassThrough.MatchString(c) {
			add(rule0051S1, i, verdictViolates, "a datagram of our own sent on the game's socket")
		}
		if rawSends && reThread.MatchString(c) {
			add(rule0051S1, i, verdictViolates, "a thread started in a file that sends its own datagrams")
		}
		if manager || mechanism {
			continue
		}
		hookLine := func() {
			if reSocketName.MatchString(n) {
				add(rule0051S1, i, verdictViolates, "a hook on a socket function")
			}
			if reLogHook.MatchString(n) {
				add(rule0051S1, i, verdictViolates, "a hook that reads another module's log text")
			}
			recon(i)
		}
		if m := rePCHook.FindStringSubmatch(c); m != nil && m[groupSecond] == "&" {
			verdict, basis := t.pcRegisteredVerdict(p, m[1])
			add(rule0034H2, i, verdict, basis)
			hookLine()
		}
		if m := reRawHook.FindStringSubmatch(c); m != nil {
			// The wrapper's own forwarding call is not a site; its callers are.
			if at, wrapper := wrappers[firstFunc(t.factsOf(p), i)]; !wrapper || at != i {
				verdict, basis := t.recorded(p, i, m[1], callTarget(c, reRawHook))
				add(rule0034H2, i, verdict, basis)
				hookLine()
			}
		}
		for _, name := range sortedKeys(wrappers) {
			call := regexp.MustCompile(`\b` + name + `\s*\(`)
			if call.MatchString(c) && !isDefinition(t.factsOf(p), i) {
				verdict, basis := t.recorded(p, i, name+", a wrapper of MH_CreateHook or nevr_hooking::Attach", callTarget(c, call))
				add(rule0034H2, i, verdict, basis)
				hookLine()
			}
		}
		if m := reOutsideHook.FindStringSubmatch(c); m != nil {
			add(rule0034H2, i, verdictViolates, m[1]+" installs outside the hook manager")
		}
		if reQuestHook.MatchString(c) && !reTemplate.MatchString(c) {
			add(rule0034H2, i, verdictCompliant, "installs through the sentinel's GOT backend, the hook manager on Quest")
			hookLine()
			if catModule != "" {
				questCopy(i)
			}
		}
		if reObserver.MatchString(c) && !reObserverOff.MatchString(c) {
			add(rule0034H2, i, verdictCompliant, "an observer on the runtime's own detour, not a second hook")
		}
		if reMemcpy.MatchString(c) {
			found := -1
			for j := i - 1; j >= 0 && j >= i-prologueLookback; j-- {
				if rePrologueChk.MatchString(s.code[j]) {
					found = j
					break
				}
			}
			if found >= 0 {
				add(rulePrologue, i, verdictCompliant, fmt.Sprintf("the expected bytes are compared at %s:%d", p, found+1))
			} else {
				add(rulePrologue, i, verdictViolates, fmt.Sprintf("no compare of the expected bytes in the %d lines before the write", prologueLookback))
			}
			measurement(i)
		}
		if reCheckedApply.MatchString(c) {
			add(rulePrologue, i, verdictCompliant, "nevr_checked_patch::Apply compares the expected bytes before it writes")
			measurement(i)
		}
	}
	return out
}

// firstFunc is the name of the function around line, or "".
func firstFunc(f fileFacts, line int) string {
	_, _, text, ok := f.function(line)
	if !ok {
		return ""
	}
	if m := reFuncName.FindStringSubmatch(text); m != nil {
		return m[1]
	}
	return ""
}

// isDefinition reports whether a function opens on line: the wrapper's definition, not a call of it.
func isDefinition(f fileFacts, line int) bool {
	if line+1 >= len(f.openers) {
		return false
	}
	start, _, _, ok := f.function(line + 1)
	return ok && start == line
}

// sortedKeys is a map's keys in order, so the detectors add sites in a fixed order.
func sortedKeys(m map[string]int) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

// pcRegisteredVerdict decides ADR 0034 H2 for a PC install through PatchDetour or the shim.
func (t *tree) pcRegisteredVerdict(p, fn string) (string, string) {
	switch fn {
	case "PatchDetour":
		return verdictCompliant, "PatchDetour records the address with HookGuard (N84)"
	case "DetourAttach":
		if t.shim != "" {
			return verdictCompliant, "DetourAttach is the shim macro of " + t.shim + ", which installs through PatchDetour (N84)"
		}
		return verdictViolates, "DetourAttach is not mapped to PatchDetour anywhere in the scope"
	}
	if t.shim != "" && forwardsTo(t.files[p], "DetourAttach") {
		return verdictCompliant, "AttachTracked forwards to DetourAttach, the shim macro of " + t.shim + " (PatchDetour, N84)"
	}
	return verdictViolates, "AttachTracked does not reach PatchDetour within the scope"
}

// forwardsTo reports whether the file defines AttachTracked with a call to fn in the lines after its opening brace.
func forwardsTo(s source, fn string) bool {
	re := regexp.MustCompile(`\b` + fn + `\s*\(`)
	for i, c := range s.code {
		if !reAttachDef.MatchString(c) {
			continue
		}
		for j := i; j < len(s.code) && j <= i+definitionLookahd; j++ {
			if re.MatchString(s.code[j]) {
				return true
			}
		}
	}
	return false
}

// resolve decides the sites that rest on their commit, reading git blame once per file, and drops the sites a rule
// does not cover.
func (t *tree) resolve(sites []site, commit func(p string, lines []int) (map[int]commitFacts, error)) ([]site, error) {
	need := map[string][]int{}
	for _, st := range sites {
		if st.decide != nil {
			need[st.file] = append(need[st.file], st.line+1)
		}
	}
	got := map[string]map[int]commitFacts{}
	files := make([]string, 0, len(need))
	for p := range need {
		files = append(files, p)
	}
	sort.Strings(files)
	for _, p := range files {
		lines := uniqueSorted(need[p])
		facts, err := commit(p, lines)
		if err != nil {
			return nil, err
		}
		got[p] = facts
	}
	var out []site
	for _, st := range sites {
		if st.decide != nil {
			cf, ok := got[st.file][st.line+1]
			if !ok {
				return nil, fmt.Errorf("git blame gave no commit for %s:%d", st.file, st.line+1)
			}
			st.verdict, st.basis = st.decide(cf)
			if st.verdict == "" {
				continue
			}
		}
		out = append(out, st)
	}
	return out, nil
}

func uniqueSorted(in []int) []int {
	sort.Ints(in)
	var out []int
	for i, v := range in {
		if i == 0 || v != in[i-1] {
			out = append(out, v)
		}
	}
	return out
}

// findings turns sites into findings, each with a stable id and liveness. Each detector adds at most one site per
// rule and line, so a (rule, file, line) is decided once (TestPlantedViolationsAreFound checks it).
func (t *tree) findings(sites []site) []Finding {
	ordinal := map[string]int{}
	var out []Finding
	sort.SliceStable(sites, func(a, b int) bool {
		if sites[a].file != sites[b].file {
			return sites[a].file < sites[b].file
		}
		if sites[a].line != sites[b].line {
			return sites[a].line < sites[b].line
		}
		return sites[a].rule < sites[b].rule
	})
	for _, st := range sites {
		ff := t.factsOf(st.file)
		s := t.files[st.file]
		text := normalized(s.code[st.line])
		anchor := st.rule + "\x00" + st.file + "\x00" + text
		ordinal[anchor]++
		sum := sha256.Sum256([]byte(fmt.Sprintf("%s\x00%d", anchor, ordinal[anchor])))
		live, why := ff.liveness(s, st.line)
		ev := strings.TrimSpace(s.raw[st.line])
		if len(ev) > evidenceMax {
			ev = ev[:evidenceMax]
		}
		out = append(out, Finding{
			ID: "SA-" + hex.EncodeToString(sum[:])[:idHexLen], Rule: st.rule, Verdict: st.verdict,
			File: st.file, Line: st.line + 1, Evidence: ev, Basis: st.basis, Liveness: live, LivenessBasis: why,
		})
	}
	return out
}
