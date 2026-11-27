package treetests

import (
	"path"
	"regexp"
	"strings"
)

// definesPytest matches a test pytest collects: a module-level or method `def test...`, or a class named Test... or one
// that derives from a TestCase (the current map's definesPytest, tools/cmd/test-map/coverage.go).
var definesPytest = regexp.MustCompile(`(?m)^\s*(async\s+)?def\s+test\w*\s*\(|^class\s+(Test\w*|\w+\s*\([^)]*TestCase[^)]*\))`)

// pyModule is a tools module a test can import: its file, and the pattern that finds an import of it in a text.
type pyModule struct {
	file string
	stem string // every alternative of re spells it, so a text without it matches none
	re   *regexp.Regexp
}

// pyModules returns the tools modules a test can import: each tools/*.py that is not a test, whose stem is unique among the
// tracked Python files (the current map's moduleRes, tools/cmd/test-map/coverage.go).
func pyModules(tracked []string) map[string]pyModule {
	stems := map[string]int{}
	for _, f := range tracked {
		if strings.HasSuffix(f, pytestEnd) {
			stems[strings.TrimSuffix(path.Base(f), pytestEnd)]++
		}
	}
	mods := map[string]pyModule{}
	for _, f := range tracked {
		if path.Dir(f) != toolsTree || !strings.HasSuffix(f, pytestEnd) || strings.HasPrefix(path.Base(f), pytestStart) {
			continue
		}
		stem := strings.TrimSuffix(path.Base(f), pytestEnd)
		if stems[stem] != 1 {
			continue
		}
		q := regexp.QuoteMeta(stem)
		mods[stem] = pyModule{
			file: f,
			stem: stem,
			re:   regexp.MustCompile(`(?m)(^|\n)\s*(import|from)\s+(\w+\.)*` + q + `\b|import_module\(['"]` + q + `['"]|\b` + q + `\.py\b`),
		}
	}
	return mods
}

// importsStem reports whether a Python text imports the module stem: import stem, from stem import, or a dotted form of either.
func importsStem(text, stem string) bool {
	if !strings.Contains(text, stem) {
		return false // the pattern spells the stem, so a text without it imports nothing named so (and the compile is skipped)
	}
	return regexp.MustCompile(`(?m)^\s*(import|from)\s+(\w+\.)*` + regexp.QuoteMeta(stem) + `\b`).MatchString(text)
}

// coverPytest covers each pytest test by what its text names (refsOf) and the tools modules it imports, and each fixture by the
// tests that import it. A test is a test_*.py file that defines a test. A test_*.py file that defines none is a fixture: pytest
// collects nothing from it, so it has no id of its own (the current map's rule, tools/cmd/test-map/coverage.go, references).
func coverPytest(root string, tracked []string, cov Coverage) error {
	mods := pyModules(tracked)
	texts := map[string]string{}
	var tests, fixtures []string
	for _, f := range tracked {
		if _, ok := pytestID(f); !ok {
			continue
		}
		text, err := readFile(root, f)
		if err != nil {
			return err
		}
		texts[f] = text
		if definesPytest.MatchString(text) {
			tests = append(tests, f)
		} else {
			fixtures = append(fixtures, f)
		}
	}
	for _, f := range tests {
		id, _ := pytestID(f)
		cov.add(f, id)
		coverText(texts[f], id, tracked, mods, cov)
		for _, fx := range fixtures {
			if importsStem(texts[f], strings.TrimSuffix(path.Base(fx), pytestEnd)) {
				cov.add(fx, id)
				coverText(texts[fx], id, tracked, mods, cov)
			}
		}
	}
	return nil
}

// coverText gives id every tracked file the text names and every tools module the text imports.
func coverText(text, id string, tracked []string, mods map[string]pyModule, cov Coverage) {
	for h := range refsOf(text, tracked) {
		cov.add(h, id)
	}
	for _, m := range mods {
		if strings.Contains(text, m.stem) && m.re.MatchString(text) {
			cov.add(m.file, id)
		}
	}
}
