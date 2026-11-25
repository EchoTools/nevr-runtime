package main

import (
	"bytes"
	_ "embed"
	"encoding/json"
	"fmt"
	"regexp"
	"sort"
	"strings"
	"time"
)

// schemaID is the report format this command writes. schemaV1 is the format before it, which validate and diff still
// read with the rules of that version (no reviewed_by_hand, no item totals). A change to the report's fields is a new
// version, with its own schema file; a reader refuses a version it does not know.
const (
	schemaID = "nevr-standards-audit/v2"
	schemaV1 = "nevr-standards-audit/v1"
)

// reportSchema is the JSON Schema of the report, checked into the repository beside the command.
//
//go:embed report.schema.json
var reportSchema []byte

// Report is one run of the audit: what was read, what was decided, and the counts.
type Report struct {
	Schema       string       `json:"schema"`
	Rev          string       `json:"rev"`
	RulesRev     string       `json:"rules_rev"`
	Scope        []string     `json:"scope"`
	GeneratedAt  string       `json:"generated_at"`
	Agent        string       `json:"agent"`
	Model        string       `json:"model"`
	Catalog      CatalogInfo  `json:"catalog"`
	RuleSources  []RuleSource `json:"rule_sources"`
	FilesScanned []string     `json:"files_scanned"`
	Findings     []Finding    `json:"findings"`
	Summary      Summary      `json:"summary"`
}

// CatalogInfo is the catalog version and its rules, so a report is read without this command's source.
type CatalogInfo struct {
	Version string `json:"version"`
	Rules   []rule `json:"rules"`
}

// RuleSource is one document or ruling the run held the tree to, at the version it read.
type RuleSource struct {
	Kind            string   `json:"kind"`
	Ref             string   `json:"ref"`
	Path            string   `json:"path"`
	Blob            string   `json:"blob"`
	Status          string   `json:"status"`
	StatusLine      string   `json:"status_line"`
	ViolationItems  []string `json:"violation_items"`
	UnlabelledItems int      `json:"unlabelled_items"`
	CheckedItems    []string `json:"checked_items"`
	// ReviewedByHand is the violation items no catalog rule decides, in the order of violation_items: the items the
	// answer must name as not checked. Absent in a v1 report; in a v2 report an empty list, never absent.
	ReviewedByHand []string `json:"reviewed_by_hand"`
}

// Finding is one rule decided at one site.
type Finding struct {
	ID            string `json:"id"`
	Rule          string `json:"rule"`
	Verdict       string `json:"verdict"`
	File          string `json:"file"`
	Line          int    `json:"line"`
	Evidence      string `json:"evidence"`
	Basis         string `json:"basis"`
	Liveness      string `json:"liveness"`
	LivenessBasis string `json:"liveness_basis"`
}

// Summary counts the findings.
type Summary struct {
	Findings   int                  `json:"findings"`
	Violates   int                  `json:"violates"`
	Compliant  int                  `json:"compliant"`
	Unverified int                  `json:"unverified"`
	Live       int                  `json:"live"`
	Dead       int                  `json:"dead"`
	ByRule     map[string]RuleCount `json:"by_rule"`
	// ItemsChecked and ItemsByHand total, over every rule source, the items a catalog rule checks and the items left to a
	// reviewer. They are set in a v2 report and absent (nil) in a v1 report.
	ItemsChecked *int `json:"items_checked,omitempty"`
	ItemsByHand  *int `json:"items_by_hand,omitempty"`
}

// RuleCount is one rule's verdict counts.
type RuleCount struct {
	Violates   int `json:"violates"`
	Compliant  int `json:"compliant"`
	Unverified int `json:"unverified"`
}

// summarize counts findings; every catalog rule has an entry, so a rule with no site reads 0, not absent.
func summarize(findings []Finding, rules []rule) Summary {
	s := Summary{ByRule: map[string]RuleCount{}}
	for _, r := range rules {
		s.ByRule[r.ID] = RuleCount{}
	}
	for _, f := range findings {
		c := s.ByRule[f.Rule]
		switch f.Verdict {
		case verdictViolates:
			s.Violates++
			c.Violates++
		case verdictCompliant:
			s.Compliant++
			c.Compliant++
		case verdictUnverified:
			s.Unverified++
			c.Unverified++
		}
		s.ByRule[f.Rule] = c
		if f.Liveness == liveDead {
			s.Dead++
		} else {
			s.Live++
		}
	}
	s.Findings = len(findings)
	return s
}

var (
	reFullSHA = regexp.MustCompile(`^[0-9a-f]{40}$`)
	reID      = regexp.MustCompile(`^SA-[0-9a-f]{16}$`)
)

// parseReport reads a report strictly: unknown fields, a wrong schema version and every broken invariant are errors,
// each naming what is wrong. A report that passes is one the diff can trust.
func parseReport(data []byte) (Report, error) {
	var r Report
	dec := json.NewDecoder(bytes.NewReader(data))
	dec.DisallowUnknownFields()
	if err := dec.Decode(&r); err != nil {
		return r, fmt.Errorf("not a report of schema %s or %s: %v", schemaV1, schemaID, err)
	}
	var problems []string
	bad := func(format string, a ...any) { problems = append(problems, fmt.Sprintf(format, a...)) }
	v1 := r.Schema == schemaV1
	if !v1 && r.Schema != schemaID {
		bad("schema is %q, not %q or %q", r.Schema, schemaV1, schemaID)
	}
	if !reFullSHA.MatchString(r.Rev) {
		bad("rev %q is not a full commit id", r.Rev)
	}
	if !reFullSHA.MatchString(r.RulesRev) {
		bad("rules_rev %q is not a full commit id", r.RulesRev)
	}
	if len(r.Scope) == 0 || !sort.StringsAreSorted(r.Scope) {
		bad("scope is empty or not sorted")
	}
	if _, err := time.Parse(time.RFC3339, r.GeneratedAt); err != nil {
		bad("generated_at %q is not RFC 3339", r.GeneratedAt)
	}
	if strings.TrimSpace(r.Agent) == "" || strings.TrimSpace(r.Model) == "" {
		bad("agent and model are required")
	}
	if r.Catalog.Version == "" || len(r.Catalog.Rules) == 0 {
		bad("catalog has no version or no rules")
	}
	rules := map[string]bool{}
	for _, ru := range r.Catalog.Rules {
		rules[ru.ID] = true
	}
	kinds := map[string]bool{kindADR: true, kindAgents: true, kindStandard: true, kindNRule: true, kindRuling: true}
	for _, src := range r.RuleSources {
		if !kinds[src.Kind] {
			bad("rule source %q has kind %q", src.Ref, src.Kind)
		}
		if src.Kind == kindADR && src.Status == "" {
			bad("ADR %s has no status", src.Ref)
		}
		label := src.Kind + ":" + src.Ref
		switch {
		case v1 && src.ReviewedByHand != nil:
			bad("%s: reviewed_by_hand is not a v1 field", label)
		case !v1 && src.ReviewedByHand == nil:
			bad("%s: reviewed_by_hand is absent", label)
		case !v1:
			for _, p := range partitionProblems(src) {
				bad("%s", p)
			}
		}
	}
	if v1 && (r.Summary.ItemsChecked != nil || r.Summary.ItemsByHand != nil) {
		bad("summary items_checked and items_by_hand are not v1 fields")
	}
	if !v1 && (r.Summary.ItemsChecked == nil || r.Summary.ItemsByHand == nil) {
		bad("summary items_checked or items_by_hand is absent")
	}
	ids := map[string]bool{}
	for i, f := range r.Findings {
		if !reID.MatchString(f.ID) {
			bad("finding %d: id %q", i, f.ID)
		}
		if ids[f.ID] {
			bad("finding %d: id %s repeats", i, f.ID)
		}
		ids[f.ID] = true
		if !rules[f.Rule] {
			bad("finding %s: rule %q is not in the catalog", f.ID, f.Rule)
		}
		if f.Verdict != verdictViolates && f.Verdict != verdictCompliant && f.Verdict != verdictUnverified {
			bad("finding %s: verdict %q", f.ID, f.Verdict)
		}
		if f.Liveness != liveLive && f.Liveness != liveDead {
			bad("finding %s: liveness %q", f.ID, f.Liveness)
		}
		if f.Line < 1 || f.File == "" || f.Basis == "" || f.LivenessBasis == "" {
			bad("finding %s: file, line, basis and liveness_basis are required", f.ID)
		}
		if !inScope(f.File, r.Scope) {
			bad("finding %s: %s is outside the scope", f.ID, f.File)
		}
	}
	want := summaryOf(r.Findings, r.Catalog.Rules, r.RuleSources, !v1)
	got, _ := json.Marshal(r.Summary)
	exp, _ := json.Marshal(want)
	if !bytes.Equal(got, exp) {
		bad("summary does not count the findings: has %s, the findings give %s", got, exp)
	}
	if len(problems) > 0 {
		return r, fmt.Errorf("invalid report:\n  %s", strings.Join(problems, "\n  "))
	}
	return r, nil
}

// summaryOf counts a report's findings and, when items is set (a v2 report), its item totals over every rule source.
func summaryOf(findings []Finding, rules []rule, sources []RuleSource, items bool) Summary {
	s := summarize(findings, rules)
	if items {
		checked, byHand := itemTotals(sources)
		s.ItemsChecked, s.ItemsByHand = &checked, &byHand
	}
	return s
}

// itemTotals counts, over every rule source, the items a catalog rule checks and the items left to a reviewer.
func itemTotals(sources []RuleSource) (checked, byHand int) {
	for _, s := range sources {
		checked += len(s.CheckedItems)
		byHand += len(s.ReviewedByHand)
	}
	return checked, byHand
}

// reviewedFor returns the violation items no catalog rule decides, in the order of violation_items.
func reviewedFor(violation, checked []string) []string {
	decided := map[string]bool{}
	for _, c := range checked {
		decided[c] = true
	}
	out := []string{}
	for _, v := range violation {
		if !decided[v] {
			out = append(out, v)
		}
	}
	return out
}

// partitionProblems names each way a v2 source's checked_items and reviewed_by_hand fail to split its
// violation_items: an item in both, in neither, or named but not a violation item, and a reviewed_by_hand that is not
// the violation items minus the checked ones in order.
func partitionProblems(src RuleSource) []string {
	label := src.Kind + ":" + src.Ref
	var out []string
	inViolation := map[string]bool{}
	for _, v := range src.ViolationItems {
		inViolation[v] = true
	}
	checked := map[string]bool{}
	for _, c := range src.CheckedItems {
		checked[c] = true
		if !inViolation[c] {
			out = append(out, fmt.Sprintf("%s: checked_items item %s is not a violation item", label, c))
		}
	}
	byHand := map[string]bool{}
	for _, h := range src.ReviewedByHand {
		byHand[h] = true
		switch {
		case !inViolation[h]:
			out = append(out, fmt.Sprintf("%s: reviewed_by_hand item %s is not a violation item", label, h))
		case checked[h]:
			out = append(out, fmt.Sprintf("%s: %s is in both checked_items and reviewed_by_hand", label, h))
		}
	}
	for _, v := range src.ViolationItems {
		if !checked[v] && !byHand[v] {
			out = append(out, fmt.Sprintf("%s: %s is in neither checked_items nor reviewed_by_hand", label, v))
		}
	}
	if want := reviewedFor(src.ViolationItems, src.CheckedItems); strings.Join(want, ",") != strings.Join(src.ReviewedByHand, ",") {
		out = append(out, fmt.Sprintf("%s: reviewed_by_hand is not violation_items minus checked_items, in order", label))
	}
	return out
}

// inScope reports whether p is one of the scope's paths or below one.
func inScope(p string, scope []string) bool {
	for _, s := range scope {
		s = strings.TrimSuffix(s, "/")
		if p == s || strings.HasPrefix(p, s+"/") {
			return true
		}
	}
	return false
}
