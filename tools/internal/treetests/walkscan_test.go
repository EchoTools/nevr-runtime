package treetests

import (
	"reflect"
	"testing"
)

// A pytest test that walks src/ for *.cpp is a scanner for the files it walks, derived from its text; a fixture the test imports
// adds the fixture's walk; a test with no walk is no scanner (#2881: the generator's walks, read from the tree).
func TestDiscoverWalkScannersReadsAPytestsWalkFromItsText(t *testing.T) {
	t.Parallel()
	const head = "from pathlib import Path\n\nROOT = Path(__file__).resolve().parents[2]\n\n"
	root := newRepo(t, map[string]string{
		"tools/tests/test_walks_src.py": head + "def test_a():\n    for p in sorted((ROOT / \"src\").rglob(\"*.cpp\")):\n        pass\n",
		"tools/tests/test_plain.py":     "def test_b():\n    pass\n",
		"tools/tests/test_uses_fx.py":   "import test_fx\n\ndef test_c():\n    pass\n",
		"tools/tests/test_fx.py":        head + "DOCS = list((ROOT / \"docs\").rglob(\"*.md\"))\n",
	})
	got, err := DiscoverWalkScanners(root)
	if err != nil {
		t.Fatal(err)
	}
	want := []Scanner{
		{Name: "walk-test_uses_fx", Globs: []string{"docs/**/*.md"}, Tests: []string{"pytest:test_uses_fx"}},
		{Name: "walk-test_walks_src", Globs: []string{"src/**/*.cpp"}, Tests: []string{"pytest:test_walks_src"}},
	}
	if !reflect.DeepEqual(got, want) {
		t.Errorf("scanners = %+v, want %+v", got, want)
	}
}
