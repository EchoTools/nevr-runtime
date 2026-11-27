// Package adrlinks finds an ADR that amends, supersedes or replaces another ADR and is not named back by it.
//
// An ADR file is docs/adr/NNNN-<slug>.md. Its Status paragraph runs from the line that starts "Status:" to the next
// blank line. Two kinds of sentence state a relation to another ADR:
//
//   - in the Status paragraph, any sentence with a verb "amends", "supersedes" or "replaces" (the ADRs it names after the
//     verb, up to a "builds on", "related" or "read together" clause) is an edge from this ADR to each of them; any
//     sentence with "amended by", "superseded by" or "replaced by" followed by an ADR is an edge from that ADR to this one.
//   - in the body, a sentence that begins "This record", "This ADR", "This decision" or "It" (an optional "also") and then
//     one of those three verbs is an edge from this ADR to each ADR the sentence names after the verb (a "This amends ..." sentence
//     is not read). In a sentence with two verbs each number takes the nearest verb before it.
//
// An ADR is named by "ADR NNNN" or by its file name "NNNN-<slug>.md" (so also "docs/adr/NNNN-<slug>.md"). The end that did not state an
// edge (the target of a forward sentence, the newer ADR of a "superseded by") names it back when its own Status paragraph names the ADR that stated it, in either form. A miss is
// an edge whose other end does not, or whose other end is no ADR file in the directory.
//
// The shape follows adr-tools, whose `adr link` and `adr new -s` write a link into the Status section of both ADRs (a
// forward link in the source, the reverse link in the target). The departures: this check reads prose, not a link
// line, so any naming of the ADR in the Status paragraph counts, not the words "Superceded by"; and it covers "amends",
// for which adr-tools has no built-in type (its `adr link 12 Amends 10 "Amended by"` is the documented use of the
// generic link).
package adrlinks

import (
	"fmt"
	"io/fs"
	"path"
	"regexp"
	"sort"
	"strings"
)

// numberWidth is the number of digits in an ADR number.
const numberWidth = 4

// Where an edge was read.
const (
	WhereStatus = "status"
	WhereBody   = "body"
)

// Edge is one relation an ADR states: From amends, supersedes or replaces To.
type Edge struct {
	From, To string // ADR numbers, four digits
	Kind     string // amends, supersedes or replaces
	Where    string // WhereStatus or WhereBody
	Sentence string // the sentence the edge was read from
	Stater   string // the ADR whose text states the edge: From for a forward sentence, To for "superseded by"
}

// Miss is an Edge whose other end (the one that did not state it) does not name the stating ADR in its Status paragraph, or
// is no ADR file.
type Miss struct {
	Edge
	Reason string // "status of ADR <other> names no ADR <stater>" or "no ADR file <other>"
	File   string // the file of the end that did not state the edge, empty when there is none
}

// pair is the two ends of an edge; two statements about one pair are one edge.
type pair struct{ from, to string }

// Report is the result of a Scan.
type Report struct {
	ADRs   int // ADR files read
	Edges  []Edge
	Misses []Miss
}

var (
	digits    = fmt.Sprintf(`\d{%d}`, numberWidth)
	numberRe  = regexp.MustCompile(digits)
	fileRe    = regexp.MustCompile(`^(` + digits + `)-[a-z0-9-]+\.md$`)
	refRe     = regexp.MustCompile(`ADR\s+(` + digits + `)|\b(` + digits + `)-[a-z][a-z0-9-]*\.md`)
	forwardRe = regexp.MustCompile(`(?i)\b(amends|supersedes|replaces)\b`)
	backRe    = regexp.MustCompile(`(?i)\b(?P<verb>amended|superseded|replaced)\s+by\s+(?P<target>(?:ADR\s+|docs/adr/)` + digits + `|` + digits + `-[a-z][a-z0-9-]*\.md)`)
	cutRe     = regexp.MustCompile(`(?i)\b(builds on|related|read together)\b`)
	bodyRe    = regexp.MustCompile(`(?i)^[*_\s]*(?:this (?:record|adr|decision)|it)(?: also)?\s+(amends|supersedes|replaces)\b`)
	// sentenceEnd is a full stop followed by space and the start of a sentence (a capital, a bullet, an underscore, a backtick, a
	// quote, a bracket or a digit); "0.742" and "e.g. x" do not end one.
	sentenceEnd = regexp.MustCompile("\\.\\s+[A-Z*\\-`\"(\\[_0-9]")
)

// verbKind maps the verb of a backward form to the kind of the forward edge it states.
var verbKind = map[string]string{"amended": "amends", "superseded": "supersedes", "replaced": "replaces"}

// numbersIn returns the ADR numbers s names, in order, without repeats.
func numbersIn(s string) []string {
	var out []string
	seen := map[string]bool{}
	for _, m := range refRe.FindAllStringSubmatch(s, -1) {
		n := numberRe.FindString(m[0])
		if !seen[n] {
			seen[n] = true
			out = append(out, n)
		}
	}
	return out
}

// sentences splits normalised text into sentences.
func sentences(text string) []string {
	var out []string
	for {
		loc := sentenceEnd.FindStringSubmatchIndex(text)
		if loc == nil {
			break
		}
		cut := loc[0] + 1 // keep the full stop
		out = append(out, strings.TrimSpace(text[:cut]))
		text = text[cut:]
	}
	if t := strings.TrimSpace(text); t != "" {
		out = append(out, t)
	}
	return out
}

func normalise(lines []string) string {
	return strings.Join(strings.Fields(strings.Join(lines, " ")), " ")
}

// split returns the Status paragraph (the lines from "Status:" to the next blank line) and the other lines of an ADR.
func split(content string) (status string, body []string) {
	var st []string
	in, done := false, false
	for _, line := range strings.Split(content, "\n") {
		switch {
		case !done && !in && strings.HasPrefix(line, "Status:"):
			in = true
			st = append(st, line)
		case in && strings.TrimSpace(line) == "":
			in, done = false, true
		case in:
			st = append(st, line)
		default:
			body = append(body, line)
		}
	}
	return normalise(st), body
}

// paragraphs joins the body into paragraphs, one per run of non-blank lines, skipping fenced code.
func paragraphs(lines []string) []string {
	var out, cur []string
	fenced := false
	flush := func() {
		if len(cur) > 0 {
			out = append(out, normalise(cur))
			cur = nil
		}
	}
	for _, l := range lines {
		if strings.HasPrefix(strings.TrimSpace(l), "```") {
			flush()
			fenced = !fenced
			continue
		}
		if fenced {
			continue
		}
		if strings.TrimSpace(l) == "" {
			flush()
			continue
		}
		cur = append(cur, l)
	}
	flush()
	return out
}

// forwardEdges returns the edges the sentence states from this ADR.
func forwardEdges(from, sentence, where string) []Edge {
	first := forwardRe.FindStringIndex(sentence)
	if first == nil {
		return nil
	}
	text := sentence[first[0]:]
	if c := cutRe.FindStringIndex(text); c != nil {
		text = text[:c[0]]
	}
	verbs := forwardRe.FindAllStringIndex(text, -1)
	var out []Edge
	seen := map[string]bool{}
	for _, ref := range refRe.FindAllStringIndex(text, -1) {
		n := numberRe.FindString(text[ref[0]:ref[1]])
		if n == from || seen[n] {
			continue
		}
		seen[n] = true
		// The kind is the nearest verb before the number: "amends ADR 1 and supersedes ADR 2" has two kinds.
		verb := verbs[0]
		for _, v := range verbs {
			if v[0] < ref[0] {
				verb = v
			}
		}
		out = append(out, Edge{From: from, To: n, Kind: strings.ToLower(text[verb[0]:verb[1]]), Where: where, Sentence: sentence, Stater: from})
	}
	return out
}

// backwardEdges returns the edges the sentence states towards this ADR ("superseded by ADR N" is N supersedes this).
func backwardEdges(to, sentence string) []Edge {
	var out []Edge
	verbIdx, targetIdx := backRe.SubexpIndex("verb"), backRe.SubexpIndex("target")
	for _, m := range backRe.FindAllStringSubmatch(sentence, -1) {
		if n := numberRe.FindString(m[targetIdx]); n != to {
			out = append(out, Edge{From: n, To: to, Kind: verbKind[strings.ToLower(m[verbIdx])], Where: WhereStatus, Sentence: sentence, Stater: to})
		}
	}
	return out
}

// Scan reads every ADR file directly in dir of fsys and reports each edge whose other end does not name it back.
func Scan(fsys fs.FS, dir string) (Report, error) {
	entries, err := fs.ReadDir(fsys, dir)
	if err != nil {
		return Report{}, err
	}
	status := map[string]string{} // number -> Status paragraph
	files := map[string]string{}  // number -> file path
	bodies := map[string][]string{}
	var numbers []string
	for _, e := range entries {
		m := fileRe.FindStringSubmatch(e.Name())
		if e.IsDir() || m == nil {
			continue
		}
		data, err := fs.ReadFile(fsys, path.Join(dir, e.Name()))
		if err != nil {
			return Report{}, err
		}
		st, body := split(string(data))
		status[m[1]], files[m[1]], bodies[m[1]] = st, path.Join(dir, e.Name()), body
		numbers = append(numbers, m[1])
	}
	sort.Strings(numbers)

	rep := Report{ADRs: len(numbers)}
	seen := map[pair]bool{}
	add := func(edges []Edge) {
		for _, e := range edges {
			key := pair{e.From, e.To}
			if !seen[key] {
				seen[key] = true
				rep.Edges = append(rep.Edges, e)
			}
		}
	}
	for _, n := range numbers {
		for _, s := range sentences(status[n]) {
			add(forwardEdges(n, s, WhereStatus))
			add(backwardEdges(n, s))
		}
		for _, p := range paragraphs(bodies[n]) {
			for _, s := range sentences(p) {
				if bodyRe.MatchString(s) {
					add(forwardEdges(n, s, WhereBody))
				}
			}
		}
	}
	sort.SliceStable(rep.Edges, func(i, j int) bool {
		a, b := rep.Edges[i], rep.Edges[j]
		if a.From != b.From {
			return a.From < b.From
		}
		return a.To < b.To
	})
	for _, e := range rep.Edges {
		other := e.To
		if e.Stater == e.To {
			other = e.From
		}
		file, ok := files[other]
		switch {
		case !ok:
			rep.Misses = append(rep.Misses, Miss{Edge: e, Reason: "no ADR file " + other})
		case !contains(numbersIn(status[other]), e.Stater):
			rep.Misses = append(rep.Misses, Miss{Edge: e, Reason: "status of ADR " + other + " names no ADR " + e.Stater, File: file})
		}
	}
	return rep, nil
}

func contains(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}
