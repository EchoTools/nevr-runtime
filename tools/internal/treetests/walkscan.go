package treetests

import (
	"path"
	"strings"
)

// Scanner is a check that reads every file its globs match, wherever the file lives: the shape of testmap.Scanner, which this
// package cannot import (testmap imports it).
type Scanner struct {
	Name  string
	Globs []string
	Tests []string
}

// WalkScannerPrefix starts the name of each scanner derived from a test's walk.
const WalkScannerPrefix = "walk-"

// PyWalkScanners derives a scanner for each pytest test among files that walks the repository: from its own text and from the
// text of each fixture (a test_*.py that defines no test) it imports. read returns the text of a file.
func PyWalkScanners(files []string, read func(string) (string, error)) ([]Scanner, error) {
	texts := map[string]string{}
	var fixtures, tests []string
	for _, f := range files {
		if _, ok := pytestID(f); !ok {
			continue
		}
		text, err := read(f)
		if err != nil {
			return nil, err
		}
		texts[f] = text
		if definesPytest.MatchString(text) {
			tests = append(tests, f)
		} else {
			fixtures = append(fixtures, f)
		}
	}
	var out []Scanner
	for _, f := range tests {
		stem := strings.TrimSuffix(path.Base(f), pytestEnd)
		set := map[string]bool{}
		for _, g := range PyWalks(texts[f]) {
			set[g] = true
		}
		for _, fx := range fixtures {
			if importsStem(texts[f], strings.TrimSuffix(path.Base(fx), pytestEnd)) {
				for _, g := range PyWalks(texts[fx]) {
					set[g] = true
				}
			}
		}
		if len(set) > 0 {
			out = append(out, Scanner{Name: WalkScannerPrefix + stem, Globs: sortedKeys(set), Tests: []string{"pytest:" + stem}})
		}
	}
	return out, nil
}

// DiscoverWalkScanners reads the tracked files of root and derives the walk scanners of its pytest tests.
func DiscoverWalkScanners(root string) ([]Scanner, error) {
	tracked, err := trackedFiles(root)
	if err != nil {
		return nil, err
	}
	return PyWalkScanners(tracked, func(file string) (string, error) { return readFile(root, file) })
}
