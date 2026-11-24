package main

// catalogVersion names this rule catalog. It changes whenever a rule is added, removed, or decides differently, so a
// comparison of two reports can tell a changed tree from a changed catalog.
const catalogVersion = "1"

// Verdicts and liveness values a finding carries.
const (
	verdictViolates   = "VIOLATES"
	verdictCompliant  = "COMPLIANT"
	verdictUnverified = "UNVERIFIED"
	liveLive          = "live"
	liveDead          = "dead"
)

// Kinds of rule source. "ruling" is a decision that binds the tree but has no ADR yet; its ref names it, and the rule
// moves to kind "adr" when an ADR records it.
const (
	kindADR      = "adr"
	kindAgents   = "agents"
	kindStandard = "standard"
	kindNRule    = "n-rule"
	kindRuling   = "ruling"
)

// rule is one entry of the catalog: what it cites and the statement it checks. Its id is "<kind>:<ref>:<section>"
// (the section left out when the source has none), and never changes once a report has used it.
type rule struct {
	ID        string `json:"id"`
	Kind      string `json:"source_kind"`
	Ref       string `json:"source_ref"`
	Section   string `json:"section"`
	Statement string `json:"statement"`
}

// Rule ids. Each is also the key of a detector in scan.go.
const (
	ruleSocketHooks   = "ruling:no-socket-hooks"
	ruleOutside       = "ruling:no-outside-channel"
	rule0034H1        = "adr:0034:H1"
	rule0034H2        = "adr:0034:H2"
	rule0038D1        = "adr:0038:decision-1"
	rule0038T1        = "adr:0038:T1"
	rulePrologue      = "agents:Guardrails:prologue-validation"
	ruleQuestCopy     = "agents:Project:quest-copy"
	ruleN125          = "n-rule:N125"
	ruleN82           = "n-rule:N82"
	noADRYet          = "no ADR yet (#2817)"
	agentsPath        = "AGENTS.md"
	standardsDir      = "docs/standards"
	adrDir            = "docs/adr"
	nRulesPath        = "docs/standards/n-rules.md"
	adrViolationTitle = "## Finding a violation"
)

// catalog is every rule this version checks, in the order a report lists them.
var catalog = []rule{
	{ruleSocketHooks, kindRuling, "no-socket-hooks", noADRYet,
		"No hook on the game's socket send or receive functions (sendto, recvfrom), on PC or Quest, and no saved pointer to the real one taken for such a hook."},
	{ruleOutside, kindRuling, "no-outside-channel", noADRYet,
		"No communication outside the game's own channels: no datagram of our own on the game's socket, no thread that drives such sends, and no hook that reads another module's log text as a channel."},
	{rule0034H1, kindADR, "0034", "H1",
		"No page-protection call (VirtualProtect, mprotect, mmap, mremap) and no store into a code-pointer slot of a game library outside the hook manager."},
	{rule0034H2, kindADR, "0034", "H2",
		"Every install path registers with the hook manager: on PC PatchDetour, or a direct MinHook or Hooking::Attach install whose function records that same target with HookGuard (a nevr_hook_guard::Record whose first argument ends in the same name, with its qualifiers, as the install's target: two different expressions that end in one name compare equal); on Quest the sentinel's GOT backend. InstallImportHook, InstallChainedImportHook, SwapWord and got_swap never do."},
	{rule0038D1, kindADR, "0038", "decision-1",
		"Reconstruct, then hook: read the function, write what it does, hook it. Applies to hooks added from the ADR on (the line's commit descends from the ADR's first commit). COMPLIANT when the file cites a reconstruction of its own (src/combat/<stem>/, docs/quest/combat/<stem>.md); VIOLATES when the file says its code is not a reconstruction (compiled nearly as another author wrote it, ported whole, taken verbatim, to be reconstructed) and cites none; UNVERIFIED otherwise (a credit line such as \"Ported from\" is not evidence either way)."},
	{rule0038T1, kindADR, "0038", "T1",
		"A byte patch added from the ADR on carries a recorded measurement and reason, in the commit that added it (decision 4: the PR states them). Amends AGENTS.md \"Guardrails\" (prefer a hook to a byte patch)."},
	{rulePrologue, kindAgents, "Guardrails", "prologue-validation",
		"A binary patch checks the expected bytes before it writes; never a blind write."},
	{ruleQuestCopy, kindAgents, "Project", "quest-copy",
		"A file under src/quest that does what a PC file does uses the shared one; a Quest-only copy states a platform reason in its commit message. A Quest hook in a file that names a PC EchoCombat module is taken as such a copy."},
	{ruleN125, kindNRule, "N125", "",
		"The game-loop setjmp on g_gameLoopJmpBuf and its longjmp live in crash_recovery.cpp."},
	{ruleN82, kindNRule, "N82", "",
		"Only crash_recovery.cpp's vectored handler acts on EXCEPTION_BREAKPOINT; every other one returns EXCEPTION_CONTINUE_SEARCH for it."},
}

// adrItemsChecked lists, per ADR, the "Finding a violation" items a rule of this catalog decides. A report lists every
// item of every ADR and marks these as checked; the rest are the audit's stated gap, not an assumed pass.
var adrItemsChecked = map[string][]string{
	"0034": {"H1", "H2"},
	"0038": {"T1"},
}

// managerFiles are the hook manager's own files and its write helper, which ADR 0034 ("Finding a violation", Scope)
// puts out of scope: they are where the manager writes, not a second manager.
var managerFiles = map[string]bool{
	"src/quest/sentinel/got_hook.cpp":      true,
	"src/quest/sentinel/libr15_attach.cpp": true,
	"src/runtime/hook/patching.h":          true,
	"src/core/hooking.h":                   true,
	"src/runtime/hook/process_memory.h":    true,
}

// mechanismFiles apply other files' rows or forward their calls. Their install lines are not sites of their own: each
// row or call site they serve is its own finding, so counting them too would state one fact twice.
var mechanismFiles = map[string]string{
	"src/runtime/hook/script_hooks.cpp": "applies the rows of the script-hook tables; each row is its own finding",
	"src/runtime/combat/cat_compat.cpp": "the shim the ported files call; each call site is its own finding",
}

// crashRecovery is the one file N125 and N82 allow.
const crashRecovery = "src/runtime/lifecycle/crash_recovery.cpp"
