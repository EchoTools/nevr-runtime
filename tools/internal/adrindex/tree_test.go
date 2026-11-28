package adrindex

import (
	"os"
	"strings"
	"testing"
)

// repoRoot is the checkout, from this package's directory.
const repoRoot = "../../.."

// adrDir is the ADR directory of the checkout: a change to any file under "docs/adr" runs these tests.
const adrDir = "docs/adr"

// G1 over the tree: docs/adr/INDEX.md is the text the generator writes from the ADRs' front matter.
func TestTreeIndexIsGenerated(t *testing.T) {
	t.Parallel()
	ok, res, err := Current(os.DirFS(repoRoot), adrDir, Areas)
	if err != nil {
		t.Fatal(err)
	}
	if !ok {
		t.Fatalf("%s/%s differs from the generated text (%d problems); run `just go-tools && build/go-tools/adr-index`",
			adrDir, IndexName, len(res.Problems))
	}
}

// G2 over the tree: every file but INDEX.md is named NNNN-<slug>.md, and every ADR names areas of the vocabulary, carries a summary within the bound, and its title's number is
// its file's.
func TestTreeEveryADRHasAreasAndASummary(t *testing.T) {
	t.Parallel()
	adrs, err := Load(os.DirFS(repoRoot), adrDir)
	if err != nil {
		t.Fatal(err)
	}
	if len(adrs) == 0 {
		t.Fatalf("no ADR read from %s", adrDir)
	}
	misnamed, err := Misnamed(os.DirFS(repoRoot), adrDir)
	if err != nil {
		t.Fatal(err)
	}
	var lines []string
	for _, p := range append(misnamed, Check(adrs, Areas)...) {
		lines = append(lines, p.Where+": "+p.Reason)
	}
	if len(lines) > 0 {
		t.Fatalf("%d ADR front-matter problem(s):\n%s", len(lines), strings.Join(lines, "\n"))
	}
}

// G4 over the tree: every area of the vocabulary is named by at least one ADR.
func TestTreeEveryAreaIsUsed(t *testing.T) {
	t.Parallel()
	adrs, err := Load(os.DirFS(repoRoot), adrDir)
	if err != nil {
		t.Fatal(err)
	}
	if unused := Unused(adrs, Areas); len(unused) > 0 {
		t.Fatalf("areas no ADR names (a defect of tools/internal/adrindex/areas.go): %s", strings.Join(unused, ", "))
	}
}
