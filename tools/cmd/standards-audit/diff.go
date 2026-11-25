package main

import (
	"fmt"
	"io"
	"os"
	"sort"
	"strings"
)

// Change kinds a comparison prints.
const (
	changeNew       = "NEW"
	changeResolved  = "RESOLVED"
	changeChanged   = "CHANGED"
	changeUnchanged = "UNCHANGED"
)

// diffArgs is the number of reports diff compares.
const diffArgs = 2

// The order a comparison prints its kinds in.
const (
	rankNew = iota
	rankResolved
	rankChanged
	rankUnchanged
)

var changeRank = map[string]int{changeNew: rankNew, changeResolved: rankResolved, changeChanged: rankChanged, changeUnchanged: rankUnchanged}

// change is one finding's line in a comparison.
type change struct {
	kind string
	f    Finding
	was  Finding
}

// compare matches findings by id. A finding in both with another verdict or liveness is CHANGED; one whose only
// difference is its line number (code moved) is UNCHANGED.
func compare(older, newer Report) []change {
	old := map[string]Finding{}
	for _, f := range older.Findings {
		old[f.ID] = f
	}
	cur := map[string]bool{}
	var out []change
	for _, f := range newer.Findings {
		cur[f.ID] = true
		was, ok := old[f.ID]
		switch {
		case !ok:
			out = append(out, change{kind: changeNew, f: f})
		case was.Verdict != f.Verdict || was.Liveness != f.Liveness:
			out = append(out, change{kind: changeChanged, f: f, was: was})
		default:
			out = append(out, change{kind: changeUnchanged, f: f, was: was})
		}
	}
	for _, f := range older.Findings {
		if !cur[f.ID] {
			out = append(out, change{kind: changeResolved, f: f})
		}
	}
	sort.SliceStable(out, func(a, b int) bool {
		if changeRank[out[a].kind] != changeRank[out[b].kind] {
			return changeRank[out[a].kind] < changeRank[out[b].kind]
		}
		if out[a].f.File != out[b].f.File {
			return out[a].f.File < out[b].f.File
		}
		if out[a].f.Line != out[b].f.Line {
			return out[a].f.Line < out[b].f.Line
		}
		return out[a].f.Rule < out[b].f.Rule
	})
	return out
}

func cmdDiff(args []string, stdout, stderr io.Writer) int {
	if len(args) != diffArgs {
		fmt.Fprintln(stderr, "standards-audit diff: two report paths are required, the older first")
		return exitUsage
	}
	for _, p := range args {
		if _, err := os.Stat(p); err != nil {
			fmt.Fprintf(stderr, "standards-audit diff: %v\n", err)
			return exitUsage
		}
	}
	older, err := readReport(args[0])
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit diff: %v\n", err)
		return exitInvalid
	}
	newer, err := readReport(args[1])
	if err != nil {
		fmt.Fprintf(stderr, "standards-audit diff: %v\n", err)
		return exitInvalid
	}
	fmt.Fprintf(stdout, "older rev=%s catalog=%s scope=%s\nnewer rev=%s catalog=%s scope=%s\n", older.Rev,
		older.Catalog.Version, strings.Join(older.Scope, ","), newer.Rev, newer.Catalog.Version, strings.Join(newer.Scope, ","))
	if strings.Join(older.Scope, ",") != strings.Join(newer.Scope, ",") {
		fmt.Fprintln(stdout, "note: the scopes differ, so a finding outside the common scope reads as NEW or RESOLVED")
	}
	if older.Catalog.Version != newer.Catalog.Version {
		fmt.Fprintln(stdout, "note: the catalog versions differ, so a change may be the catalog's and not the tree's")
	}
	if older.Schema != newer.Schema {
		fmt.Fprintf(stdout, "note: the schema versions differ (%s, %s): a v1 report has no reviewed_by_hand and no item totals\n",
			older.Schema, newer.Schema)
	}
	counts := map[string]int{}
	for _, c := range compare(older, newer) {
		counts[c.kind]++
		switch c.kind {
		case changeChanged:
			fmt.Fprintf(stdout, "%s %s %s %s:%d %s/%s -> %s/%s\n", c.kind, c.f.ID, c.f.Rule, c.f.File, c.f.Line,
				c.was.Verdict, c.was.Liveness, c.f.Verdict, c.f.Liveness)
		default:
			fmt.Fprintf(stdout, "%s %s %s %s:%d %s %s\n", c.kind, c.f.ID, c.f.Rule, c.f.File, c.f.Line, c.f.Verdict, c.f.Liveness)
		}
	}
	fmt.Fprintf(stdout, "new=%d resolved=%d changed=%d unchanged=%d\n", counts[changeNew], counts[changeResolved],
		counts[changeChanged], counts[changeUnchanged])
	return 0
}
