package adrlinks

import (
	"strings"
	"testing"
	"testing/fstest"
)

const dir = "docs/adr"

// Counts a test expects.
const (
	oneEdge   = 1
	twoEdges  = 2
	adrsInSet = 2
)

// adr is a minimal ADR file: a title, its Status paragraph, then the rest.
func adr(status, rest string) *fstest.MapFile {
	return &fstest.MapFile{Data: []byte("# ADR\n\nStatus: " + status + "\n\n## Context\n\n" + rest + "\n")}
}

func set(files map[string]*fstest.MapFile) fstest.MapFS {
	m := fstest.MapFS{}
	for name, f := range files {
		m[dir+"/"+name] = f
	}
	return m
}

func scan(t *testing.T, files map[string]*fstest.MapFile) Report {
	t.Helper()
	rep, err := Scan(set(files), dir)
	if err != nil {
		t.Fatal(err)
	}
	return rep
}

// A pair that names each other passes: one edge, no miss.
func TestPairNamedBackPasses(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted. Amended by ADR 0002.", "Text."),
		"0002-new.md": adr("accepted. Amends ADR 0001 rule 2.", "Text."),
	})
	if len(rep.Edges) != oneEdge || len(rep.Misses) != 0 {
		t.Fatalf("edges=%d misses=%v, want one edge and no miss", len(rep.Edges), rep.Misses)
	}
	if rep.ADRs != adrsInSet {
		t.Fatalf("ADRs = %d", rep.ADRs)
	}
}

// A pair where the older Status does not name the newer is a miss that carries the numbers, the sentence and the reason.
func TestPairNotNamedBackIsReported(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted.", "Mentions ADR 0002 only in the body."),
		"0002-new.md": adr("accepted. Amends ADR 0001 rule 2.", "Text."),
	})
	if len(rep.Misses) != oneEdge {
		t.Fatalf("misses = %v, want one", rep.Misses)
	}
	m := rep.Misses[0]
	if m.From != "0002" || m.To != "0001" || m.Kind != "amends" || m.Where != WhereStatus {
		t.Fatalf("miss = %+v", m)
	}
	if m.Reason != "status of ADR 0001 names no ADR 0002" || !strings.Contains(m.Sentence, "Amends ADR 0001 rule 2.") {
		t.Fatalf("reason %q sentence %q", m.Reason, m.Sentence)
	}
}

// "superseded by <file>" in the older Status is an edge from the newer ADR, and the newer one must name the older.
func TestBackwardFormNeedsTheForwardEnd(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("superseded by docs/adr/0002-new.md; nothing implements it.", "Text."),
		"0002-new.md": adr("accepted.", "Text."),
	})
	if len(rep.Misses) != oneEdge || rep.Misses[0].From != "0002" || rep.Misses[0].To != "0001" || rep.Misses[0].Kind != "supersedes" || rep.Misses[0].Reason != "status of ADR 0002 names no ADR 0001" {
		t.Fatalf("misses = %+v", rep.Misses)
	}
}

// An edge to a number with no ADR file is a miss that says so.
func TestUnknownTargetIsReported(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0002-new.md": adr("accepted. Supersedes ADR 0009.", "Text."),
	})
	if len(rep.Misses) != oneEdge || rep.Misses[0].Reason != "no ADR file 0009" || rep.Misses[0].File != "" {
		t.Fatalf("misses = %+v", rep.Misses)
	}
}

// A first-person body sentence is an edge, read in the body.
func TestBodyFirstPersonSentenceIsAnEdge(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted.", "Text."),
		"0002-new.md": adr("accepted.", "**It amends ADR 0001 in one place:** the rule."),
	})
	if len(rep.Misses) != oneEdge || rep.Misses[0].Where != WhereBody {
		t.Fatalf("misses = %+v", rep.Misses)
	}
}

// Sentences that state no relation make no edge: a build-on clause, a question, a negation with no ADR, a self-reference, and
// a Status-like line after the first blank line.
func TestNonRelationsMakeNoEdge(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted.", "Text."),
		"0002-new.md": adr("accepted. Builds on ADR 0001. Neither is superseded by this record. Amends ADR 0002.",
			"Whether decision 6 amends ADR 0001 is open.\n\nAmends ADR 0001 in a later paragraph."),
	})
	if len(rep.Edges) != 0 {
		t.Fatalf("edges = %+v, want none", rep.Edges)
	}
}

// One sentence with two verbs names both targets; a "builds on" clause ends the list.
func TestSeveralTargetsAndTheBuildsOnCut(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-a.md": adr("accepted.", "Text."),
		"0002-b.md": adr("accepted.", "Text."),
		"0003-c.md": adr("accepted. Amends ADR 0001 and supersedes ADR 0002, and builds on ADR 0004.", "Text."),
	})
	if len(rep.Edges) != twoEdges || len(rep.Misses) != twoEdges {
		t.Fatalf("edges=%+v misses=%d", rep.Edges, len(rep.Misses))
	}
	kinds := map[string]string{}
	for _, e := range rep.Edges {
		kinds[e.To] = e.Kind
	}
	if kinds["0001"] != "amends" || kinds["0002"] != "supersedes" {
		t.Fatalf("each number takes the nearest verb before it, got %v", kinds)
	}
}

// A back-pointer that is only in a later paragraph of the older ADR is not in its Status and does not count.
func TestBackPointerOutsideStatusDoesNotCount(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted.", "ADR 0002 amends this."),
		"0002-new.md": adr("accepted. Amends ADR 0001.", "Text."),
	})
	if len(rep.Misses) != oneEdge {
		t.Fatalf("misses = %+v", rep.Misses)
	}
}

// Two statements about one pair (Status and body, or two verbs) are one edge.
func TestOnePairIsOneEdge(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("accepted.", "Text."),
		"0002-new.md": adr("accepted. Amends ADR 0001.", "It also supersedes ADR 0001 decision 1."),
	})
	if len(rep.Edges) != oneEdge {
		t.Fatalf("edges = %+v", rep.Edges)
	}
}

// A full stop ends the target list: a number named in the next sentence is not a target.
func TestSentenceEndsTheTargetList(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-a.md": adr("accepted.", "Text."),
		"0003-c.md": adr("accepted. Amends ADR 0001. The numbers of ADR 0004 and ADR 0005 differ.", "Text."),
	})
	if len(rep.Edges) != oneEdge || rep.Edges[0].To != "0001" {
		t.Fatalf("edges = %+v", rep.Edges)
	}
}

// A first-person sentence inside a code fence is an example, not a statement.
func TestFencedExampleIsNotAnEdge(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-a.md": adr("accepted.", "Text."),
		"0002-b.md": adr("accepted.", "```\nIt amends ADR 0001.\n```"),
	})
	if len(rep.Edges) != 0 {
		t.Fatalf("edges = %+v", rep.Edges)
	}
}

// Edges come out ordered by the ADR they start from, whichever end stated them.
func TestEdgesAreOrderedByStartingADR(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-a.md": adr("superseded by ADR 0003.", "Text."),
		"0002-b.md": adr("accepted. Amends ADR 0001.", "Text."),
		"0003-c.md": adr("accepted.", "Text."),
	})
	if len(rep.Edges) != twoEdges || rep.Edges[0].From != "0002" || rep.Edges[1].From != "0003" {
		t.Fatalf("edges = %+v", rep.Edges)
	}
}

// A back-pointer that is only the file name of the stating ADR counts, as ADR 0005 and ADR 0045 do on the release line.
func TestFileNameBackPointerCounts(t *testing.T) {
	rep := scan(t, map[string]*fstest.MapFile{
		"0001-old.md": adr("superseded by docs/adr/0002-new.md; nothing implements it.", "Text."),
		"0002-new.md": adr("accepted. Supersedes `docs/adr/0001-old.md` (the v1 packages).", "Text."),
	})
	if len(rep.Edges) != oneEdge || len(rep.Misses) != 0 {
		t.Fatalf("edges=%+v misses=%+v", rep.Edges, rep.Misses)
	}
}

// "related" and "read together" end the target list as "builds on" does.
func TestRelatedAndReadTogetherEndTheList(t *testing.T) {
	for _, clause := range []string{"related to ADR 0004", "read together with ADR 0004"} {
		rep := scan(t, map[string]*fstest.MapFile{
			"0001-a.md": adr("accepted.", "Text."),
			"0003-c.md": adr("accepted. Amends ADR 0001; "+clause+".", "Text."),
		})
		if len(rep.Edges) != oneEdge {
			t.Fatalf("%q: edges = %+v", clause, rep.Edges)
		}
	}
}

// Each opener of a first-person body sentence is read, with or without "also".
func TestBodyOpenersAreRead(t *testing.T) {
	for _, opener := range []string{"This record amends", "This ADR amends", "This decision amends", "It amends", "It also amends", "this record also amends"} {
		rep := scan(t, map[string]*fstest.MapFile{
			"0001-a.md": adr("accepted.", "Text."),
			"0002-b.md": adr("accepted.", opener+" ADR 0001 in one place."),
		})
		if len(rep.Edges) != oneEdge || rep.Edges[0].Where != WhereBody {
			t.Fatalf("%q: edges = %+v", opener, rep.Edges)
		}
	}
}

// A sentence that starts with a backtick, a quote, a bracket or a digit starts a new sentence: its numbers are not targets.
func TestNextSentenceMayStartWithCodeOrDigit(t *testing.T) {
	for _, next := range []string{"`x` is in ADR 0002.", "\"x\" is in ADR 0002.", "(see ADR 0002).", "5 rows of ADR 0002.", "_x_ is in ADR 0002.", "* x is in ADR 0002.", "- x is in ADR 0002.", "[x](y) is in ADR 0002."} {
		rep := scan(t, map[string]*fstest.MapFile{
			"0001-a.md": adr("accepted.", "Text."),
			"0003-c.md": adr("accepted. Amends ADR 0001. "+next, "Text."),
		})
		if len(rep.Edges) != oneEdge || rep.Edges[0].To != "0001" {
			t.Fatalf("%q: edges = %+v", next, rep.Edges)
		}
	}
}
