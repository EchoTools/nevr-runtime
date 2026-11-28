// Package adrindex reads the front matter of every ADR and writes docs/adr/INDEX.md from it.
//
// An ADR file is docs/adr/NNNN-<slug>.md. Its front matter is the block between its first two "---" lines (the atwd read
// contract, docs/standards/naming.md). The index reads two keys of it:
//
//	areas: [quest-hooks, quest-libr15-patch]
//	summary: the decision, one line, at most MaxSummaryChars characters
//
// The areas are names from the closed vocabulary Areas (areas.go). The index has one section per area, in vocabulary order:
// the area's description, then one line per ADR that names the area, with the ADR's number and summary. An ADR that names
// several areas is under each.
//
// The guards (each a test of this package):
//
//   - G1, Current: docs/adr/INDEX.md is byte for byte the generated text.
//   - G2, Misnamed and Check: every file of the directory but INDEX.md is named NNNN-<slug>.md; every ADR has a list of
//     areas, each in the vocabulary and named once; a summary that is not empty, is at most MaxSummaryChars characters and
//     is one YAML plain scalar (no leading indicator, no ": ", " #" or tab, no ":" at the end) that YAML reads as a string
//     (no bool, null, number, timestamp, "<<" or "="); areas and summary as the
//     two keys after read_via and audience; and a "# ADR NNNN:" heading whose number is its file's.
//   - G4, Unused: every area of the vocabulary is named by at least one ADR.
//
// Generate refuses to render while a G2 or G4 problem stands, so the index never lists what the front matter does not say.
package adrindex

import (
	"errors"
	"fmt"
	"io/fs"
	"path"
	"regexp"
	"slices"
	"strings"
	"unicode/utf8"
)

// MaxSummaryChars is the longest summary an ADR's front matter may carry, in characters (not bytes).
const MaxSummaryChars = 120

// IndexName is the file the index is written to, in the ADR directory.
const IndexName = "INDEX.md"

// frontMatterFence opens and closes the front matter.
const frontMatterFence = "---"

// The two front-matter keys the index reads, and the two they follow, in this order.
const (
	keyReadVia  = "read_via"
	keyAudience = "audience"
	keyAreas    = "areas"
	keySummary  = "summary"
)

// keyOrder is the run of front-matter keys the two the index reads must sit in: they follow read_via and audience.
var keyOrder = []string{keyReadVia, keyAudience, keyAreas, keySummary}

var (
	// fileRe is an ADR file name; its group is the number.
	fileRe = regexp.MustCompile(`^(\d{4})-[a-z0-9-]+\.md$`)
	// headingRe is an ADR's title line; its group is the number.
	headingRe = regexp.MustCompile(`^# ADR (\d{4}):`)
	// keyRe is a front-matter line "key: value" (the value may be empty).
	keyRe = regexp.MustCompile(`^([a-z_]+):(?:\s(.*))?$`)
)

// yamlIndicators are the characters that cannot start a YAML plain scalar (YAML 1.2, section 5.3, c-indicator).
const yamlIndicators = "-?:,[]{}#&*!|>'\"%@`"

// yamlBreakers are the sequences that end a YAML plain scalar inside a line: ": " starts a mapping value, " #" a comment.
var yamlBreakers = []string{": ", " #"}

// yamlTab is refused anywhere in a summary: a tab before "#" starts a comment, and a tab is white space YAML trims.
const yamlTab = "\t"

// yamlKeyEnd is refused as a summary's last character: a plain scalar that ends with ":" is read as a mapping key.
const yamlKeyEnd = ":"

// yamlTyped is each implicit type a YAML reader gives a plain scalar that would make a summary read back as something
// other than the string written, for two readers: PyYAML's safe_load (YAML 1.1; the resolvers of yaml/resolver.py,
// Resolver.add_implicit_resolver) and YAML 1.2's core schema (the 1.2.2 spec, section 10.3.2, tag resolution). The core
// schema's bool and null forms are a subset of the 1.1 ones; its int and float forms are not (1e3, 019, 0o17 are strings to
// 1.1), so they are their own rows. A summary any row matches is refused.
var yamlTyped = []struct {
	kind string
	re   *regexp.Regexp
}{
	{"bool", regexp.MustCompile(`^(?:yes|Yes|YES|no|No|NO|true|True|TRUE|false|False|FALSE|on|On|ON|off|Off|OFF)$`)},
	{"null", regexp.MustCompile(`^(?:~|null|Null|NULL)$`)}, // the empty value is the "no summary" problem
	{"int", regexp.MustCompile(`^(?:[-+]?0b[0-1_]+|[-+]?0[0-7_]+|[-+]?(?:0|[1-9][0-9_]*)|[-+]?0x[0-9a-fA-F_]+|` +
		`[-+]?[1-9][0-9_]*(?::[0-5]?[0-9])+)$`)},
	{"float", regexp.MustCompile(`^(?:[-+]?(?:[0-9][0-9_]*)\.[0-9_]*(?:[eE][-+][0-9]+)?|\.[0-9][0-9_]*(?:[eE][-+][0-9]+)?|` +
		`[-+]?[0-9][0-9_]*(?::[0-5]?[0-9])+\.[0-9_]*|[-+]?\.(?:inf|Inf|INF)|\.(?:nan|NaN|NAN))$`)},
	{"timestamp", regexp.MustCompile(`^(?:[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]|[0-9][0-9][0-9][0-9]-[0-9][0-9]?-[0-9][0-9]?` +
		`(?:[Tt]|[ \t]+)[0-9][0-9]?:[0-9][0-9]:[0-9][0-9](?:\.[0-9]*)?(?:[ \t]*(?:Z|[-+][0-9][0-9]?(?::[0-9][0-9])?))?)$`)},
	{"int", regexp.MustCompile(`^(?:[-+]?[0-9]+|0o[0-7]+|0x[0-9a-fA-F]+)$`)}, // YAML 1.2 core schema
	{"float", regexp.MustCompile(`^(?:[-+]?(?:\.[0-9]+|[0-9]+(?:\.[0-9]*)?)(?:[eE][-+]?[0-9]+)?|[-+]?\.(?:inf|Inf|INF)|` +
		`\.(?:nan|NaN|NAN))$`)}, // YAML 1.2 core schema
	{"merge key", regexp.MustCompile(`^<<$`)},
	{"value key", regexp.MustCompile(`^=$`)},
}

// yamlTypeOf returns the kind of the first implicit type that reads s as other than a string, or "" when none does.
func yamlTypeOf(s string) string {
	for _, t := range yamlTyped {
		if t.re.MatchString(s) {
			return t.kind
		}
	}
	return ""
}

// ADR is what the index reads from one ADR file.
type ADR struct {
	File           string   // the file name, NNNN-<slug>.md
	Number         string   // NNNN from the file name
	Heading        string   // NNNN from the "# ADR NNNN:" line, empty when there is none
	Areas          []string // the areas key's list, empty when the key is absent
	AreasMalformed bool     // the areas value is not a [a, b] list
	Summary        string   // the summary key's value, empty when the key is absent
	Keys           []string // the front matter's keys, in file order
	Indented       string   // the first front-matter line indented under a key (YAML folds it into that key's value), empty when none
	Stray          string   // the first front-matter line that is neither a key, a comment, blank nor indented, empty when none
}

// Problem is one reason the index cannot be written: Where names the ADR file or the area.
type Problem struct{ Where, Reason string }

// Result is what Generate makes: the index text (empty while a problem stands), the problems, and the count of ADRs read.
type Result struct {
	Text     string
	Problems []Problem
	ADRs     int
}

// Parse reads one ADR file's front matter and heading. file is its name; the number is read from it.
func Parse(file, text string) ADR {
	a := ADR{File: file}
	if m := fileRe.FindStringSubmatch(file); m != nil {
		a.Number = m[1]
	}
	lines := strings.Split(text, "\n")
	rest := lines
	if len(lines) > 0 && strings.TrimSpace(lines[0]) == frontMatterFence {
		for i := 1; i < len(lines); i++ {
			if strings.TrimSpace(lines[i]) == frontMatterFence {
				rest = lines[i+1:]
				break
			}
			if indented(lines[i]) {
				if a.Indented == "" {
					a.Indented = lines[i]
				}
				continue
			}
			m := keyRe.FindStringSubmatch(lines[i])
			if m == nil {
				if a.Stray == "" && !commentOrBlank(lines[i]) {
					a.Stray = lines[i]
				}
				continue
			}
			value := strings.TrimSpace(m[2])
			a.Keys = append(a.Keys, m[1])
			switch m[1] {
			case keyAreas:
				a.Areas, a.AreasMalformed = parseList(value)
			case keySummary:
				a.Summary = value
			}
		}
	}
	for _, l := range rest {
		if strings.HasPrefix(l, "# ") {
			if m := headingRe.FindStringSubmatch(l); m != nil {
				a.Heading = m[1]
			}
			break
		}
	}
	return a
}

// parseList reads a YAML flow list of plain names, "[a, b]"; malformed is true when the value is not one.
func parseList(value string) (items []string, malformed bool) {
	if !strings.HasPrefix(value, "[") || !strings.HasSuffix(value, "]") {
		return nil, true
	}
	inner := strings.TrimSpace(value[1 : len(value)-1])
	if inner == "" {
		return nil, false
	}
	for _, item := range strings.Split(inner, ",") {
		items = append(items, strings.TrimSpace(item))
	}
	return items, false
}

// Load reads every ADR file (NNNN-<slug>.md) of dir, in file-name order (fs.ReadDir sorts by name); other files are not
// read.
func Load(fsys fs.FS, dir string) ([]ADR, error) {
	entries, err := fs.ReadDir(fsys, dir)
	if err != nil {
		return nil, err
	}
	var adrs []ADR
	for _, e := range entries {
		if e.IsDir() || !fileRe.MatchString(e.Name()) {
			continue
		}
		data, err := fs.ReadFile(fsys, path.Join(dir, e.Name()))
		if err != nil {
			return nil, err
		}
		adrs = append(adrs, Parse(e.Name(), string(data)))
	}
	return adrs, nil
}

// Misnamed returns the problem of each file of dir that is neither IndexName nor named NNNN-<slug>.md (G2): Load does not
// read such a file, so without this an ADR with a wrong name would be left out of the index with nothing said.
func Misnamed(fsys fs.FS, dir string) ([]Problem, error) {
	entries, err := fs.ReadDir(fsys, dir)
	if err != nil {
		return nil, err
	}
	var out []Problem
	for _, e := range entries {
		if e.IsDir() || e.Name() == IndexName || fileRe.MatchString(e.Name()) {
			continue
		}
		out = append(out, Problem{Where: e.Name(), Reason: "not an ADR file name: an ADR is NNNN-<slug>.md (lower case, " +
			"digits and -), and no other file but " + IndexName + " belongs here"})
	}
	return out, nil
}

// Check returns the G2 problems of the ADRs against the vocabulary.
func Check(adrs []ADR, areas []Area) []Problem {
	known := map[string]bool{}
	for _, ar := range areas {
		known[ar.Name] = true
	}
	var out []Problem
	add := func(a ADR, format string, args ...any) {
		out = append(out, Problem{Where: a.File, Reason: fmt.Sprintf(format, args...)})
	}
	for _, a := range adrs {
		switch {
		case a.Heading == "":
			add(a, "no \"# ADR NNNN:\" heading after the front matter")
		case a.Heading != a.Number:
			add(a, "heading names ADR %s, file is %s", a.Heading, a.Number)
		}
		switch {
		case a.AreasMalformed:
			add(a, "areas is not a list: write it as [area, area]")
		case len(a.Areas) == 0:
			add(a, "no areas: the front matter lists none")
		}
		if a.Indented != "" {
			add(a, "front matter line %q is indented: YAML folds it into the key above, so each key's value is one line", a.Indented)
		}
		if a.Stray != "" {
			add(a, "front matter line %q is neither a key nor a comment: YAML cannot read it", a.Stray)
		}
		if slices.Contains(a.Keys, keyAreas) && slices.Contains(a.Keys, keySummary) && !inOrder(a.Keys) {
			add(a, "areas and summary must follow read_via and audience, in that order, as the next two keys")
		}
		seen := map[string]bool{}
		for _, name := range a.Areas {
			switch {
			case !known[name]:
				add(a, "unknown area %s (the vocabulary is tools/internal/adrindex/areas.go)", name)
			case seen[name]:
				add(a, "area %s listed twice", name)
			}
			seen[name] = true
		}
		switch {
		case a.Summary == "":
			add(a, "no summary: the front matter carries none")
		case utf8.RuneCountInString(a.Summary) > MaxSummaryChars:
			add(a, "summary longer than %d characters (%d)", MaxSummaryChars, utf8.RuneCountInString(a.Summary))
		case yamlTypeOf(a.Summary) != "":
			add(a, "summary reads as a YAML %s, not as the text written (PyYAML's safe_load or YAML 1.2's core schema): "+
				"reword it", yamlTypeOf(a.Summary))
		case !plainScalar(a.Summary):
			add(a, "summary is not one plain YAML scalar: it starts with an indicator, ends with \":\", or holds "+
				"\": \", \" #\" or a tab")
		}
	}
	return out
}

// inOrder reports whether keys holds keyOrder as one consecutive run, areas being where the run is looked for.
func inOrder(keys []string) bool {
	at := slices.Index(keys, keyAreas) - slices.Index(keyOrder, keyAreas)
	return at >= 0 && at+len(keyOrder) <= len(keys) && slices.Equal(keys[at:at+len(keyOrder)], keyOrder)
}

// indented reports whether a front-matter line starts with white space and is not blank: YAML folds such a line into the
// value of the key above it, so it is refused (Check).
func indented(line string) bool {
	return strings.TrimSpace(line) != "" && (line[0] == ' ' || line[0] == '\t')
}

// commentOrBlank reports whether a front-matter line is blank or a YAML comment (its first non-blank character is "#").
// YAML reads neither as a key, and neither carries a value, so Parse skips them without a problem.
func commentOrBlank(line string) bool {
	t := strings.TrimSpace(line)
	return t == "" || strings.HasPrefix(t, "#")
}

// plainScalar reports whether s is one YAML plain scalar that a YAML reader takes as written: it does not start with an
// indicator, does not end with ":", and holds no ": ", no " #" and no tab. Whether YAML then types it (a bool, a number)
// is yamlTypeOf's.
func plainScalar(s string) bool {
	if strings.IndexAny(s, yamlIndicators) == 0 {
		return false
	}
	if strings.Contains(s, yamlTab) {
		return false
	}
	if strings.HasSuffix(s, yamlKeyEnd) {
		return false
	}
	for _, b := range yamlBreakers {
		if strings.Contains(s, b) {
			return false
		}
	}
	return true
}

// Unused returns the names of the areas no ADR names (G4), in vocabulary order.
func Unused(adrs []ADR, areas []Area) []string {
	used := map[string]bool{}
	for _, a := range adrs {
		for _, name := range a.Areas {
			used[name] = true
		}
	}
	var out []string
	for _, ar := range areas {
		if !used[ar.Name] {
			out = append(out, ar.Name)
		}
	}
	return out
}

// header is the index's first lines: who writes it, that nobody edits it, and how to read it.
const header = "<!-- Generated by tools/cmd/adr-index from the front matter of each docs/adr/NNNN-*.md and the areas of " +
	"tools/internal/adrindex/areas.go. Do not edit by hand: change the front matter or the areas, then run " +
	"`just go-tools && build/go-tools/adr-index`. -->\n" +
	"\n# ADR index\n\n" +
	"One section per area: its description, then each ADR that lists the area in its front matter, with the ADR's summary. " +
	"An ADR that lists several areas is under each.\n"

// Render writes the index text: the header, then one section per area in vocabulary order, each ADR under each area it
// names, in file order.
func Render(adrs []ADR, areas []Area) string {
	var b strings.Builder
	b.WriteString(header)
	for _, ar := range areas {
		fmt.Fprintf(&b, "\n## %s\n\n%s\n\n", ar.Name, ar.Description)
		for _, a := range adrs {
			if slices.Contains(a.Areas, ar.Name) {
				fmt.Fprintf(&b, "- [ADR %s](%s): %s\n", a.Number, a.File, a.Summary)
			}
		}
	}
	return b.String()
}

// Generate loads the ADRs of dir, checks them (G2) and the vocabulary (G4), and renders the index when nothing is wrong.
func Generate(fsys fs.FS, dir string, areas []Area) (Result, error) {
	adrs, err := Load(fsys, dir)
	if err != nil {
		return Result{}, err
	}
	misnamed, err := Misnamed(fsys, dir)
	if err != nil {
		return Result{}, err
	}
	res := Result{ADRs: len(adrs), Problems: append(misnamed, Check(adrs, areas)...)}
	for _, name := range Unused(adrs, areas) {
		res.Problems = append(res.Problems, Problem{Where: "area " + name, Reason: "no ADR lists it"})
	}
	if len(res.Problems) == 0 {
		res.Text = Render(adrs, areas)
	}
	return res, nil
}

// Current reports whether dir/INDEX.md is the generated text byte for byte (G1). It is false while a problem stands, and
// false when the file is absent.
func Current(fsys fs.FS, dir string, areas []Area) (bool, Result, error) {
	res, err := Generate(fsys, dir, areas)
	if err != nil || len(res.Problems) > 0 {
		return false, res, err
	}
	have, err := fs.ReadFile(fsys, path.Join(dir, IndexName))
	if errors.Is(err, fs.ErrNotExist) {
		return false, res, nil
	}
	if err != nil {
		return false, res, err
	}
	return string(have) == res.Text, res, nil
}
