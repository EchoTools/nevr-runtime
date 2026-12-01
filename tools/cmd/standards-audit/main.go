// Command standards-audit holds a scope of the tree at a rev to the repository's rules (the ADRs, AGENTS.md,
// docs/standards and the rulings that have no ADR yet) and writes one JSON report that two runs can be compared by.
//
//	standards-audit run -rev <rev> -scope <path>[,<path>...] -agent <name> -model <id> [-rules-rev <rev>] [-repo <dir>]
//	standards-audit naming [-rev <rev>] [-repo <dir>]
//	standards-audit diff <older report> <newer report>
//	standards-audit validate <report>
//
// run reads only git objects (nothing is checked out), applies the rule catalog (catalog.go) to every C and C++ file of
// the scope that is not a test, and writes the report to its one place, $XDG_STATE_HOME/nevr-runtime/standards-audit/
// (with $XDG_STATE_HOME at ~/.local/state when unset), named <rev 12>-<scope key>-<UTC time>.json, and prints the
// path. The report's form is report.schema.json (version nevr-standards-audit/v2). A finding's id is a hash of its rule,
// its file, its site's code text and that text's ordinal in the file, so the same violation has the same id in every
// run, and two runs on one rev and scope give the same ids and verdicts. Rule sources are read at -rules-rev (default:
// -rev) and recorded with their blob ids and, for each ADR, its Status line and the "Finding a violation" items the
// catalog checks.
//
// diff prints one line per finding, NEW, RESOLVED, CHANGED (verdict or liveness) or UNCHANGED, then the counts.
// validate checks a report against the schema version and its invariants.
//
// naming holds every file kind a name lives in to docs/standards/naming.md (naming.go) and prints one line per
// violation, "<rule> <file>:<line>: <the line>", with a count; exit 1 when there is one, 0 when the tree passes. This is
// the mode a gate runs; run's report mode answers the ADR questions and never exits 1 for a finding.
//
// Each invocation writes "invoked" and "finished" records to $XDG_STATE_HOME/nevr-runtime/standards-audit.jsonl
// (internal/runlog, ADR 0044 rule 13), and run adds an "audited" record with the report's path and counts.
//
// Exit codes: 0 done (naming: the tree passes); 1 validate or diff found a report invalid (naming: a violation);
// 2 a bad flag, an unknown rev or unreadable input; 74 the run log could not be written.
package main

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

const (
	toolName     = "standards-audit"
	exitInvalid  = 1
	exitUsage    = 2
	revPrefixLen = 12 // hex digits of the rev in a report's file name
	scopeKeyLen  = 8  // hex digits of the scope's hash in a report's file name
	dirPerm      = 0o755
	filePerm     = 0o644
	stampLayout  = "20060102T150405.000Z"
)

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

// run is execute with the tool's run log. A log that cannot be written is exit 74, never a run without its record.
func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation(toolName, args, getenv, stderr, func(log *slog.Logger) int {
		return execute(args, getenv, log, stdout, stderr)
	})
}

func execute(args []string, getenv func(string) string, log *slog.Logger, stdout, stderr io.Writer) int {
	if len(args) == 0 {
		fmt.Fprintln(stderr, "standards-audit: a subcommand is required: run, naming, diff or validate")
		return exitUsage
	}
	switch args[0] {
	case "run":
		return cmdRun(args[1:], getenv, log, stdout, stderr)
	case "naming":
		return cmdNaming(args[1:], stdout, stderr)
	case "diff":
		return cmdDiff(args[1:], stdout, stderr)
	case "validate":
		return cmdValidate(args[1:], stdout, stderr)
	}
	fmt.Fprintf(stderr, "standards-audit: unknown subcommand %q (run, naming, diff or validate)\n", args[0])
	return exitUsage
}

// ReportDir is the one place reports are written: beside the tool's run log, in a directory named for the tool.
func ReportDir(getenv func(string) string) (string, error) {
	p, err := runlog.Path(toolName, getenv)
	if err != nil {
		return "", err
	}
	return strings.TrimSuffix(p, ".jsonl"), nil
}

func cmdRun(args []string, getenv func(string) string, log *slog.Logger, stdout, stderr io.Writer) int {
	fl := flag.NewFlagSet("standards-audit run", flag.ContinueOnError)
	fl.SetOutput(stderr)
	rev := fl.String("rev", "", "the commit to audit")
	rulesRev := fl.String("rules-rev", "", "the commit to read the rule sources at (default: -rev)")
	scope := fl.String("scope", "", "comma-separated repository paths to audit")
	agent := fl.String("agent", "", "the seat or agent running the audit")
	model := fl.String("model", "", "the model id of the agent")
	dir := fl.String("repo", ".", "the repository")
	if err := fl.Parse(args); err != nil {
		return exitUsage
	}
	if *rev == "" || *scope == "" || *agent == "" || *model == "" {
		fmt.Fprintln(stderr, "standards-audit run: -rev, -scope, -agent and -model are required")
		return exitUsage
	}
	if *rulesRev == "" {
		*rulesRev = *rev
	}
	now := time.Now().UTC()
	rep, err := audit(repo{dir: *dir}, *rev, *rulesRev, splitScope(*scope), *agent, *model, now)
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit run: %v\n", err)
		log.Error("audit_failed", "reason", err.Error())
		return exitUsage
	}
	out, err := writeReport(rep, getenv, now)
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit run: %v\n", err)
		log.Error("report_not_written", "reason", err.Error())
		return exitUsage
	}
	log.Info("audited", "report", out, "rev", rep.Rev, "scope", strings.Join(rep.Scope, ","), "files", len(rep.FilesScanned),
		"findings", rep.Summary.Findings, "violates", rep.Summary.Violates, "compliant", rep.Summary.Compliant,
		"unverified", rep.Summary.Unverified, "catalog", rep.Catalog.Version)
	fmt.Fprintf(stdout, "report %s\nfindings=%d violates=%d compliant=%d unverified=%d live=%d dead=%d files=%d\n", out,
		rep.Summary.Findings, rep.Summary.Violates, rep.Summary.Compliant, rep.Summary.Unverified, rep.Summary.Live,
		rep.Summary.Dead, len(rep.FilesScanned))
	return 0
}

// splitScope turns the -scope flag into sorted, de-duplicated paths with no trailing slash.
func splitScope(s string) []string {
	seen := map[string]bool{}
	var out []string
	for _, p := range strings.Split(s, ",") {
		p = strings.TrimSuffix(strings.TrimSpace(p), "/")
		if p != "" && !seen[p] {
			seen[p] = true
			out = append(out, p)
		}
	}
	sort.Strings(out)
	return out
}

var errEmptyScope = errors.New("the scope names no C or C++ file at that rev")

// audit runs the catalog over the scope at rev and builds the report; now is its generated_at.
func audit(r repo, rev, rulesRev string, scope []string, agent, model string, now time.Time) (Report, error) {
	full, err := r.resolve(rev)
	if err != nil {
		return Report{}, err
	}
	fullRules, err := r.resolve(rulesRev)
	if err != nil {
		return Report{}, err
	}
	if len(scope) == 0 {
		return Report{}, errEmptyScope
	}
	entries, err := r.lsTree(full, scope...)
	if err != nil {
		return Report{}, err
	}
	var ids, order []string
	byBlob := map[string][]string{}
	for _, e := range entries {
		if !sourceExts[path.Ext(e.path)] || isTestPath(e.path) {
			continue
		}
		order = append(order, e.path)
		if _, ok := byBlob[e.blob]; !ok {
			ids = append(ids, e.blob)
		}
		byBlob[e.blob] = append(byBlob[e.blob], e.path)
	}
	if len(order) == 0 {
		return Report{}, errEmptyScope
	}
	blobs, err := r.readBlobs(ids)
	if err != nil {
		return Report{}, err
	}
	files := map[string]source{}
	for blob, paths := range byBlob {
		for _, p := range paths {
			files[p] = lex(p, blobs[blob])
		}
	}
	undefined, err := undefinedMacros(r, full, files)
	if err != nil {
		return Report{}, err
	}
	writer, err := readOne(r, full, slotWriterPath)
	if err != nil {
		return Report{}, err
	}
	t := buildTree(files, order, undefined, writer)
	commit, err := commitReader(r, full)
	if err != nil {
		return Report{}, err
	}
	sites, err := t.resolve(t.scan(), commit)
	if err != nil {
		return Report{}, err
	}
	findings := t.findings(sites)
	sources, err := ruleSources(r, fullRules)
	if err != nil {
		return Report{}, err
	}
	rules := append([]rule(nil), catalog...)
	return Report{
		Schema: schemaID, Rev: full, RulesRev: fullRules, Scope: scope, GeneratedAt: now.Format(time.RFC3339),
		Agent: agent, Model: model, Catalog: CatalogInfo{Version: catalogVersion, Rules: rules},
		RuleSources: sources, FilesScanned: order, Findings: findings, Summary: summaryOf(findings, rules, sources, true),
	}, nil
}

// adr0038Prefix finds ADR 0038 by its number, whatever its title.
const adr0038Prefix = "docs/adr/0038-"

// commitReader returns the function that reads, for lines of a file at rev, the commit that last changed each line:
// its message, and whether it descends from the first commit of ADR 0038 (every line does when rev has no ADR 0038).
// Messages and ancestry are read once per commit.
func commitReader(r repo, rev string) (func(p string, lines []int) (map[int]commitFacts, error), error) {
	entries, err := r.lsTree(rev, adrDir)
	if err != nil {
		return nil, err
	}
	adr := ""
	for _, e := range entries {
		if strings.HasPrefix(e.path, adr0038Prefix) {
			if adr, err = r.firstCommit(rev, e.path); err != nil {
				return nil, err
			}
			break
		}
	}
	cache := map[string]commitFacts{}
	return func(p string, lines []int) (map[int]commitFacts, error) {
		blame, err := r.blameLines(rev, p, lines)
		if err != nil {
			return nil, err
		}
		out := map[int]commitFacts{}
		for line, sha := range blame {
			cf, ok := cache[sha]
			if !ok {
				msg, err := r.message(sha)
				if err != nil {
					return nil, err
				}
				after := true
				if adr != "" {
					if after, err = r.isAncestor(adr, sha); err != nil {
						return nil, err
					}
				}
				cf = commitFacts{sha: sha, message: msg, after: after}
				cache[sha] = cf
			}
			out[line] = cf
		}
		return out, nil
	}, nil
}

// readOne returns one file's text at rev, or nil when rev has no such file.
func readOne(r repo, rev, p string) ([]byte, error) {
	entries, err := r.lsTree(rev, p)
	if err != nil || len(entries) == 0 {
		return nil, err
	}
	blobs, err := r.readBlobs([]string{entries[0].blob})
	if err != nil {
		return nil, err
	}
	return blobs[entries[0].blob], nil
}

var reGuardMacro = regexp.MustCompile(`^\s*#\s*(?:ifdef|ifndef|if\s+!?\s*defined\s*\(?)\s*(\w+)`)

// undefinedMacros returns the repo's own guard macros (ownMacroPrefixes) that the scope tests and that no build file
// and no source under src or sdk defines at rev.
func undefinedMacros(r repo, rev string, files map[string]source) (map[string]bool, error) {
	names := map[string]bool{}
	for _, s := range files {
		for _, c := range s.code {
			if m := reGuardMacro.FindStringSubmatch(c); m != nil {
				for _, pre := range ownMacroPrefixes {
					if strings.HasPrefix(m[1], pre) {
						names[m[1]] = true
					}
				}
			}
		}
	}
	out := map[string]bool{}
	sorted := make([]string, 0, len(names))
	for n := range names {
		sorted = append(sorted, n)
	}
	sort.Strings(sorted)
	for _, n := range sorted {
		build, err := r.grepFiles(rev, `\b`+n+`\b`, ":(glob)**/CMakeLists.txt", ":(glob)**/*.cmake", "justfile", "CMakePresets.json")
		if err != nil {
			return nil, err
		}
		defs, err := r.grepFiles(rev, `#[[:space:]]*define[[:space:]]+`+n+`\b`, "src", "sdk")
		if err != nil {
			return nil, err
		}
		if len(build) == 0 && len(defs) == 0 {
			out[n] = true
		}
	}
	return out, nil
}

var (
	reStatus    = regexp.MustCompile(`(?m)^Status:\s*(.*)$`)
	reStatusTok = regexp.MustCompile(`(?i)^\s*([a-z]+)`)
	reItem      = regexp.MustCompile(`(?m)^-\s+\*\*([A-Z][A-Z0-9]*[0-9])\.\*\*`)
	reBullet    = regexp.MustCompile(`(?m)^-\s`)
	reADRName   = regexp.MustCompile(`^docs/adr/([0-9]{4})-.*\.md$`)
)

// ruleSources lists AGENTS.md, every standard, every ADR (with its Status line and violation items) and every ruling
// in the catalog, at rev.
func ruleSources(r repo, rev string) ([]RuleSource, error) {
	entries, err := r.lsTree(rev, agentsPath, standardsDir, adrDir)
	if err != nil {
		return nil, err
	}
	var ids []string
	for _, e := range entries {
		ids = append(ids, e.blob)
	}
	blobs, err := r.readBlobs(ids)
	if err != nil {
		return nil, err
	}
	var out []RuleSource
	for _, e := range entries {
		src := RuleSource{Path: e.path, Blob: e.blob, ViolationItems: []string{}, CheckedItems: []string{}}
		switch {
		case e.path == agentsPath:
			src.Kind, src.Ref = kindAgents, agentsPath
		case strings.HasPrefix(e.path, standardsDir+"/") && strings.HasSuffix(e.path, ".md"):
			src.Kind, src.Ref = kindStandard, strings.TrimSuffix(path.Base(e.path), ".md")
		case reADRName.MatchString(e.path):
			num := reADRName.FindStringSubmatch(e.path)[1]
			src.Kind, src.Ref = kindADR, num
			text := string(blobs[e.blob])
			if m := reStatus.FindStringSubmatch(text); m != nil {
				src.StatusLine = strings.TrimSpace(m[1])
				if t := reStatusTok.FindStringSubmatch(src.StatusLine); t != nil {
					src.Status = strings.ToLower(t[1])
				}
			}
			if src.Status == "" {
				src.Status = "none"
			}
			if _, section, ok := strings.Cut(text, adrViolationTitle); ok {
				if next := strings.Index(section, "\n## "); next >= 0 {
					section = section[:next]
				}
				for _, m := range reItem.FindAllStringSubmatch(section, -1) {
					src.ViolationItems = append(src.ViolationItems, m[1])
				}
				src.UnlabelledItems = len(reBullet.FindAllString(section, -1)) - len(src.ViolationItems)
			}
			checked := map[string]bool{}
			for _, it := range adrItemsChecked[num] {
				checked[it] = true
			}
			for _, it := range src.ViolationItems {
				if checked[it] {
					src.CheckedItems = append(src.CheckedItems, it)
				}
			}
		default:
			continue
		}
		src.ReviewedByHand = reviewedFor(src.ViolationItems, src.CheckedItems)
		out = append(out, src)
	}
	for _, ru := range catalog {
		if ru.Kind == kindRuling {
			out = append(out, RuleSource{Kind: kindRuling, Ref: ru.Ref, Status: ru.Section, ViolationItems: []string{}, CheckedItems: []string{}, ReviewedByHand: []string{}})
		}
	}
	return out, nil
}

// writeReport writes rep to the report directory under a name no other run takes, stamped with now (the instant its
// generated_at was taken from), and returns its path.
func writeReport(rep Report, getenv func(string) string, now time.Time) (string, error) {
	dir, err := ReportDir(getenv)
	if err != nil {
		return "", err
	}
	if err := os.MkdirAll(dir, dirPerm); err != nil {
		return "", err
	}
	sum := sha256.Sum256([]byte(strings.Join(rep.Scope, "\n")))
	stamp := now.Format(stampLayout)
	name := fmt.Sprintf("%s-%s-%s.json", rep.Rev[:revPrefixLen], hex.EncodeToString(sum[:])[:scopeKeyLen], stamp)
	data, err := json.MarshalIndent(rep, "", " ")
	if err != nil {
		return "", err
	}
	if _, err := parseReport(data); err != nil {
		return "", fmt.Errorf("the report built does not pass its own schema: %v", err)
	}
	out := filepath.Join(dir, name)
	f, err := os.OpenFile(out, os.O_WRONLY|os.O_CREATE|os.O_EXCL, filePerm)
	if err != nil {
		return "", err
	}
	if _, err := f.Write(append(data, '\n')); err != nil {
		f.Close()
		return "", err
	}
	return out, f.Close()
}

func readReport(p string) (Report, error) {
	data, err := os.ReadFile(p)
	if err != nil {
		return Report{}, err
	}
	r, err := parseReport(data)
	if err != nil {
		return r, fmt.Errorf("%s: %v", p, err)
	}
	return r, nil
}

func cmdValidate(args []string, stdout, stderr io.Writer) int {
	if len(args) != 1 {
		fmt.Fprintln(stderr, "standards-audit validate: one report path is required")
		return exitUsage
	}
	if _, err := os.Stat(args[0]); err != nil {
		fmt.Fprintf(stderr, "standards-audit validate: %v\n", err)
		return exitUsage
	}
	r, err := readReport(args[0])
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit validate: %v\n", err)
		return exitInvalid
	}
	fmt.Fprintf(stdout, "OK %s schema=%s findings=%d\n", args[0], r.Schema, len(r.Findings))
	return 0
}
