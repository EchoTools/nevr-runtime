package adrindex

import (
	"strings"
	"testing"
	"testing/fstest"
)

// testDir is the ADR directory of the synthetic trees.
const testDir = "adr"

// testAreas is a two-area vocabulary for the synthetic trees.
var testAreas = []Area{{Name: "alpha", Description: "Alpha things."}, {Name: "beta", Description: "Beta things."}}

// noKey stands for a front-matter key the test leaves out.
const noKey = "\x00"

// adrText is an ADR file whose front matter carries the given areas and summary lines (noKey leaves the key out), headed
// "# ADR <heading>: ...".
func adrText(heading, areas, summary string) string {
	var b strings.Builder
	b.WriteString("---\n# atwd read contract\nread: whole\nread_via: cat docs/adr/x.md\naudience: all\n")
	if areas != noKey {
		b.WriteString("areas: " + areas + "\n")
	}
	if summary != noKey {
		b.WriteString("summary: " + summary + "\n")
	}
	b.WriteString("---\n\n# ADR " + heading + ": a title\n\nStatus: accepted.\n")
	return b.String()
}

// problemsOf is Check over one parsed ADR.
func problemsOf(file, text string) []Problem {
	return Check([]ADR{Parse(file, text)}, testAreas)
}

// wantProblem fails unless exactly one problem is reported and its reason holds want.
func wantProblem(t *testing.T, got []Problem, want string) {
	t.Helper()
	if len(got) != 1 || !strings.Contains(got[0].Reason, want) {
		t.Fatalf("want one problem holding %q, got %+v", want, got)
	}
}

// wantNone fails on any problem.
func wantNone(t *testing.T, got []Problem) {
	t.Helper()
	if len(got) != 0 {
		t.Fatalf("want no problem, got %+v", got)
	}
}

func TestParseReadsAreasAndSummary(t *testing.T) {
	t.Parallel()
	a := Parse("0001-a.md", adrText("0001", "[alpha, beta]", "The decision."))
	if a.Number != "0001" || a.Heading != "0001" || a.AreasMalformed || a.Summary != "The decision." ||
		strings.Join(a.Areas, ",") != "alpha,beta" {
		t.Fatalf("parsed %+v", a)
	}
}

// Only the front matter is read: a body line that looks like a key is text.
func TestParseReadsOnlyTheFrontMatter(t *testing.T) {
	t.Parallel()
	text := adrText("0001", noKey, noKey) + "\nareas: [alpha]\nsummary: Body text.\n"
	a := Parse("0001-a.md", text)
	if len(a.Areas) != 0 || a.Summary != "" {
		t.Fatalf("a body line was read as front matter: %+v", a)
	}
}

// A file that does not open with the fence has no front matter: its key-looking lines are body text (the opening-fence
// check in Parse, which reads a key only after the fence).
func TestParseReadsNoKeysWithoutAnOpeningFence(t *testing.T) {
	t.Parallel()
	text := "# ADR 0001: a title\n\nareas: [alpha]\nsummary: Body text.\n"
	a := Parse("0001-a.md", text)
	if len(a.Keys) != 0 || len(a.Areas) != 0 || a.Summary != "" {
		t.Fatalf("a file with no opening fence had its body read as front matter: %+v", a)
	}
}

// An areas value with no closing bracket is malformed, not a list of one item (the closing-bracket check in parseList).
func TestParseRefusesAnAreasListWithNoClosingBracket(t *testing.T) {
	t.Parallel()
	a := Parse("0001-a.md", adrText("0001", "[alpha", "S."))
	if !a.AreasMalformed || len(a.Areas) != 0 {
		t.Fatalf("areas [alpha (no closing bracket) read as malformed=%v items=%v, want malformed and no items", a.AreasMalformed, a.Areas)
	}
}

// A summary continued on an indented line is one value to YAML, which the index would not read as written: the
// indented line is refused (Parse records it, Check reports it).
func TestG2SummaryContinuedOnAnIndentedLineIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "First half of it"), "\n---\n", "\n  continued here.\n---\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "indented")
}

// A summary continued on an unindented line is not a key, a comment or blank, so YAML cannot read the front matter as
// written (PyYAML's safe_load raises a scanner error on it). Parse records the line and Check reports it: without that
// rule the line is skipped and the index shows the first line as the summary.
func TestG2SummaryContinuedOnAnUnindentedLineIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "First half of it"), "\n---\n", "\ncontinued here.\n---\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "neither a key nor a comment")
}

// A comment line and a blank line are front matter YAML reads and skips, so neither is a problem: every ADR carries a
// "# atwd read contract" comment inside its front matter.
func TestG2CommentAndBlankLinesInFrontMatterAreNotProblems(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "\n---\n", "\n\n# a comment\n---\n", 1)
	wantNone(t, problemsOf("0001-a.md", text))
}

// inOrder looks for the key run only where it can fit: areas must sit at the run's position, and the run must lie
// within keys. Both bounds are needed: a run that starts before index 0 or ends past the keys would index out of range.
func TestG2InOrderLooksOnlyWhereTheRunFits(t *testing.T) {
	t.Parallel()
	if !inOrder(keyOrder) {
		t.Fatalf("inOrder(%v) = false, want true", keyOrder)
	}
	for _, keys := range [][]string{{keyAreas, keySummary}, {keyReadVia, keyAudience, keyAreas}} {
		if inOrder(keys) {
			t.Fatalf("inOrder(%v) = true, want false", keys)
		}
	}
}

// Every one of the 19 YAML indicator characters starts a summary the index refuses, not only the backtick that
// TestG2SummaryStartingWithAnIndicatorIsAProblem checks. The list is written out here, not read from yamlIndicators:
// a change that shrinks the constant must fail this test, not shrink the test.
func TestG2SummaryStartingWithEveryIndicatorIsAProblem(t *testing.T) {
	t.Parallel()
	for _, c := range "-?:,[]{}#&*!|>'\"%@`" {
		got := problemsOf("0001-a.md", adrText("0001", "[alpha]", string(c)+"text"))
		if len(got) != 1 || !strings.Contains(got[0].Reason, "starts with an indicator") {
			t.Fatalf("summary starting with %q: want one indicator problem, got %+v", string(c), got)
		}
	}
}

// The heading is the first title line, even when a later line looks like an ADR heading.
func TestG2HeadingIsTheFirstTitleLine(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "# ADR 0001: a title", "# A title\n\n# ADR 0001: later", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "no \"# ADR NNNN:\" heading")
}

// G2: an ADR with no areas key, or an empty list, names no area.
func TestG2NoAreasKeyIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", noKey, "S.")), "no areas")
}

func TestG2EmptyAreasIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[]", "S.")), "no areas")
}

// G2: areas must be a flow list, [a, b].
func TestG2AreasNotAListIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "alpha", "S.")), "not a list")
}

// G2: every area is in the vocabulary, once.
func TestG2UnknownAreaIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha, gamma]", "S.")), "unknown area gamma")
}

func TestG2RepeatedAreaIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha, alpha]", "S.")), "area alpha listed twice")
}

// G2: a summary is required and not empty.
func TestG2NoSummaryIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", noKey)), "no summary")
}

func TestG2EmptySummaryIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "")), "no summary")
}

// G2: the summary bound is MaxSummaryChars characters, counted as characters, not bytes.
func TestG2SummaryAtTheBoundIsAccepted(t *testing.T) {
	t.Parallel()
	wantNone(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", strings.Repeat("a", MaxSummaryChars))))
}

func TestG2SummaryOverTheBoundIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", strings.Repeat("a", MaxSummaryChars+1))), "longer than 120")
}

func TestG2SummaryBoundCountsCharacters(t *testing.T) {
	t.Parallel()
	wantNone(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", strings.Repeat("é", MaxSummaryChars))))
}

// G2: the summary stays one YAML plain scalar, so a YAML reader of the block reads the same text.
func TestG2SummaryWithColonSpaceIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "A: b.")), "plain YAML scalar")
}

func TestG2SummaryWithSpaceHashIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "A #b.")), "plain YAML scalar")
}

// A plain scalar cannot end with ":" (YAML reads a mapping key), and a tab before "#" starts a comment; a tab is refused
// wherever it is.
func TestG2SummaryEndingWithAColonIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "Ends with a colon:")), "plain YAML scalar")
}

func TestG2SummaryWithTabHashIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "A\t#b.")), "plain YAML scalar")
}

func TestG2SummaryWithATabIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "A\tb.")), "plain YAML scalar")
}

// wantEachRefused fails unless each summary is one problem naming kind: YAML's safe_load (YAML 1.1 implicit types) reads
// it as that kind, not as the string written.
func wantEachRefused(t *testing.T, kind string, summaries ...string) {
	t.Helper()
	for _, s := range summaries {
		wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", s)), "reads as a YAML "+kind)
	}
}

func TestG2SummaryReadAsABooleanIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "bool", "true", "False", "YES", "no", "On", "OFF")
}

func TestG2SummaryReadAsNullIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "null", "~", "null", "Null", "NULL")
}

func TestG2SummaryReadAsAnIntegerIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "int", "1", "-42", "1_000", "0x1F", "0b101", "017", "1:30")
}

func TestG2SummaryReadAsAFloatIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "float", "1.5", "+1.5e+3", ".5", ".inf", "-.Inf", ".NaN", "1:30.5")
}

// YAML 1.2's core schema reads numbers PyYAML's YAML 1.1 reads as strings (section 10.3.2 of the 1.2.2 spec): a decimal
// with a leading zero, a 0o octal, an exponent without a dot or without a sign.
func TestG2SummaryReadAsACoreSchemaIntegerIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "int", "019", "0o17")
}

func TestG2SummaryReadAsACoreSchemaFloatIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "float", "1e3", "1.5e3", "1E5")
}

func TestG2SummaryReadAsATimestampIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "timestamp", "2026-01-01", "2026-1-1 10:00:00", "2026-01-01T10:00:00Z")
}

func TestG2SummaryReadAsAMergeOrValueKeyIsAProblem(t *testing.T) {
	t.Parallel()
	wantEachRefused(t, "merge key", "<<")
	wantEachRefused(t, "value key", "=")
}

// A summary that only starts like a typed value is a string to YAML and is accepted.
func TestG2SummaryThatOnlyLooksTypedIsAccepted(t *testing.T) {
	t.Parallel()
	for _, s := range []string{"True story.", "1 thing decided.", "1e3 is a string to YAML 1.1.", "Null and void."} {
		wantNone(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", s)))
	}
}

func TestG2SummaryStartingWithAnIndicatorIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0001-a.md", adrText("0001", "[alpha]", "`x` is.")), "plain YAML scalar")
}

// G2: areas and summary are the two keys after read_via and audience, in that order.
func TestG2SummaryBeforeAreasIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "areas: [alpha]\nsummary: S.\n", "summary: S.\nareas: [alpha]\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "follow read_via and audience")
}

func TestG2AreasBeforeAudienceIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "audience: all\nareas: [alpha]\n", "areas: [alpha]\naudience: all\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "follow read_via and audience")
}

func TestG2AKeyBetweenAudienceAndAreasIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "audience: all\n", "audience: all\nother: x\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "follow read_via and audience")
}

func TestG2ReadViaNotJustBeforeAudienceIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "read: whole\nread_via: cat docs/adr/x.md\n", "read_via: cat docs/adr/x.md\nread: whole\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "follow read_via and audience")
}

func TestG2AKeyBetweenAreasAndSummaryIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "areas: [alpha]\n", "areas: [alpha]\nother: x\n", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "follow read_via and audience")
}

// G2: the number in the heading is the file's.
func TestG2HeadingNumberOtherThanTheFileIsAProblem(t *testing.T) {
	t.Parallel()
	wantProblem(t, problemsOf("0002-b.md", adrText("0003", "[alpha]", "S.")), "heading names ADR 0003, file is 0002")
}

func TestG2NoHeadingIsAProblem(t *testing.T) {
	t.Parallel()
	text := strings.Replace(adrText("0001", "[alpha]", "S."), "# ADR 0001: a title", "a title", 1)
	wantProblem(t, problemsOf("0001-a.md", text), "no \"# ADR NNNN:\" heading")
}

func TestG2WellFormedADRHasNoProblem(t *testing.T) {
	t.Parallel()
	wantNone(t, problemsOf("0001-a.md", adrText("0001", "[alpha, beta]", "S.")))
}

// G4: an area no ADR names is reported; a used one is not.
func TestG4UnusedAreaIsReported(t *testing.T) {
	t.Parallel()
	got := Unused([]ADR{Parse("0001-a.md", adrText("0001", "[alpha]", "S."))}, testAreas)
	if strings.Join(got, ",") != "beta" {
		t.Fatalf("unused %v, want [beta]", got)
	}
}

func TestG4EveryAreaUsedReportsNone(t *testing.T) {
	t.Parallel()
	got := Unused([]ADR{Parse("0001-a.md", adrText("0001", "[alpha, beta]", "S."))}, testAreas)
	if len(got) != 0 {
		t.Fatalf("unused %v, want none", got)
	}
}

// tree is a synthetic ADR directory with two ADRs (one in both areas) and its index.
func tree() fstest.MapFS {
	return fstest.MapFS{
		testDir + "/0002-b.md":    {Data: []byte(adrText("0002", "[alpha, beta]", "Second."))},
		testDir + "/0001-a.md":    {Data: []byte(adrText("0001", "[alpha]", "First."))},
		testDir + "/" + IndexName: {Data: []byte("old\n")},
	}
}

// wantIndex is the index of tree(): every area in vocabulary order, each ADR under each area it lists, in number order.
const wantIndex = "<!-- Generated by tools/cmd/adr-index from the front matter of each docs/adr/NNNN-*.md and the areas of " +
	"tools/internal/adrindex/areas.go. Do not edit by hand: change the front matter or the areas, then run " +
	"`just go-tools && build/go-tools/adr-index`. -->\n" +
	"\n# ADR index\n\n" +
	"One section per area: its description, then each ADR that lists the area in its front matter, with the ADR's summary. " +
	"An ADR that lists several areas is under each.\n" +
	"\n## alpha\n\nAlpha things.\n\n" +
	"- [ADR 0001](0001-a.md): First.\n" +
	"- [ADR 0002](0002-b.md): Second.\n" +
	"\n## beta\n\nBeta things.\n\n" +
	"- [ADR 0002](0002-b.md): Second.\n"

func TestLoadReadsOnlyADRFilesInOrder(t *testing.T) {
	t.Parallel()
	adrs, err := Load(tree(), testDir)
	if err != nil {
		t.Fatal(err)
	}
	var files []string
	for _, a := range adrs {
		files = append(files, a.File)
	}
	if strings.Join(files, ",") != "0001-a.md,0002-b.md" {
		t.Fatalf("loaded %v", files)
	}
}

func TestRenderListsEachADRUnderEachArea(t *testing.T) {
	t.Parallel()
	adrs, err := Load(tree(), testDir)
	if err != nil {
		t.Fatal(err)
	}
	if got := Render(adrs, testAreas); got != wantIndex {
		t.Fatalf("index:\n%s\nwant:\n%s", got, wantIndex)
	}
}

// wantProblems is the count TestGenerateReportsProblemsAndUnusedAreas expects: the missing summary and the unused area.
const wantProblems = 2

// G2: every file of the directory but INDEX.md is an ADR named NNNN-<slug>.md; any other file is a problem that names it,
// so a misnamed ADR is never left out of the index unsaid.
func TestG2MisnamedFilesAreProblems(t *testing.T) {
	t.Parallel()
	fsys := tree()
	misnamed := []string{"0003_c.md", "0055-Bad-Name.md", "README.md"}
	for _, name := range misnamed {
		fsys[testDir+"/"+name] = &fstest.MapFile{Data: []byte(adrText("0003", "[alpha]", "S."))}
	}
	res, err := Generate(fsys, testDir, testAreas)
	if err != nil {
		t.Fatal(err)
	}
	if len(res.Problems) != len(misnamed) || res.Text != "" {
		t.Fatalf("problems %+v text %q, want one per misnamed file and no text", res.Problems, res.Text)
	}
	for i, name := range misnamed {
		if res.Problems[i].Where != name || !strings.Contains(res.Problems[i].Reason, "not an ADR file name") {
			t.Fatalf("problem %d is %+v, want %s named as not an ADR file name", i, res.Problems[i], name)
		}
	}
}

// G2: a subdirectory of the ADR directory is not a file, so Misnamed does not report it (its e.IsDir term).
func TestG2MisnamedSkipsADirectory(t *testing.T) {
	t.Parallel()
	fsys := tree()
	fsys[testDir+"/sub/x.md"] = &fstest.MapFile{Data: []byte("not an ADR")}
	got, err := Misnamed(fsys, testDir)
	if err != nil {
		t.Fatal(err)
	}
	if len(got) != 0 {
		t.Fatalf("Misnamed reported a subdirectory: %+v, want none", got)
	}
}

// Load reads only files: a directory named like an ADR is skipped, so it is neither read nor an error (its e.IsDir term).
func TestLoadSkipsADirectoryNamedLikeAnADR(t *testing.T) {
	t.Parallel()
	base, err := Load(tree(), testDir)
	if err != nil {
		t.Fatal(err)
	}
	fsys := tree()
	fsys[testDir+"/0009-dir.md/x.md"] = &fstest.MapFile{Data: []byte("not an ADR")}
	adrs, err := Load(fsys, testDir)
	if err != nil {
		t.Fatalf("Load failed on a directory named like an ADR: %v", err)
	}
	if len(adrs) != len(base) {
		t.Fatalf("Load returned %d ADRs with the directory, %d without: want the same", len(adrs), len(base))
	}
}

// Generate refuses to make an index while a G2 or G4 problem stands.
func TestGenerateReportsProblemsAndUnusedAreas(t *testing.T) {
	t.Parallel()
	fsys := fstest.MapFS{testDir + "/0001-a.md": {Data: []byte(adrText("0001", "[alpha]", noKey))}}
	res, err := Generate(fsys, testDir, testAreas)
	if err != nil {
		t.Fatal(err)
	}
	var reasons []string
	for _, p := range res.Problems {
		reasons = append(reasons, p.Where+": "+p.Reason)
	}
	joined := strings.Join(reasons, "\n")
	if len(res.Problems) != wantProblems || !strings.Contains(joined, "0001-a.md: no summary") ||
		!strings.Contains(joined, "area beta: no ADR lists it") || res.Text != "" {
		t.Fatalf("problems %v text %q", reasons, res.Text)
	}
}

// G1: Current is true only when INDEX.md is byte for byte the generated text.
func TestG1IndexEqualToTheGeneratedTextIsCurrent(t *testing.T) {
	t.Parallel()
	fsys := tree()
	fsys[testDir+"/"+IndexName] = &fstest.MapFile{Data: []byte(wantIndex)}
	ok, _, err := Current(fsys, testDir, testAreas)
	if err != nil || !ok {
		t.Fatalf("current %v err %v, want true", ok, err)
	}
}

func TestG1IndexThatDiffersIsNotCurrent(t *testing.T) {
	t.Parallel()
	ok, _, err := Current(tree(), testDir, testAreas)
	if err != nil || ok {
		t.Fatalf("current %v err %v, want false", ok, err)
	}
}

func TestG1MissingIndexIsNotCurrent(t *testing.T) {
	t.Parallel()
	fsys := tree()
	delete(fsys, testDir+"/"+IndexName)
	ok, _, err := Current(fsys, testDir, testAreas)
	if err != nil || ok {
		t.Fatalf("current %v err %v, want false", ok, err)
	}
}

// An empty INDEX.md is not current while a problem leaves nothing to render.
func TestG1IndexWithProblemsIsNotCurrent(t *testing.T) {
	t.Parallel()
	fsys := tree()
	fsys[testDir+"/"+IndexName] = &fstest.MapFile{Data: []byte{}}
	fsys[testDir+"/0002-b.md"] = &fstest.MapFile{Data: []byte(adrText("0002", "[alpha, beta]", noKey))}
	ok, res, err := Current(fsys, testDir, testAreas)
	if err != nil || ok || len(res.Problems) == 0 {
		t.Fatalf("current %v problems %v err %v, want false with problems", ok, res.Problems, err)
	}
}
