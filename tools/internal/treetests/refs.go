package treetests

import (
	"path"
	"strings"
)

// minUniqueBasename is the shortest basename a text can name a file by: a shorter one matches too much (the current map's
// constant of the same name, tools/cmd/test-map/coverage.go).
const minUniqueBasename = 7

// refsOf returns the tracked files a text names. A file is named by its repository path; or by its basename, when the
// basename is unique among the tracked files and at least minUniqueBasename long, quoted or after a slash.
func refsOf(text string, tracked []string) map[string]bool {
	hit := map[string]bool{}
	baseCount := map[string]int{}
	for _, f := range tracked {
		baseCount[path.Base(f)]++
	}
	for _, f := range tracked {
		if strings.Contains(text, f) {
			hit[f] = true
			continue
		}
		b := path.Base(f)
		if baseCount[b] == 1 && len(b) >= minUniqueBasename &&
			(strings.Contains(text, `"`+b+`"`) || strings.Contains(text, "'"+b+"'") || strings.Contains(text, "/"+b)) {
			hit[f] = true
		}
	}
	return hit
}

// coverPytestReferences covers each tracked file that a pytest test's text names (the references rule of the current map: a
// test covers the files it names). The quoted-directory, chained-part, module-import and Go-package clauses are not here yet.
func coverPytestReferences(root string, tracked []string, cov Coverage) error {
	for _, test := range tracked {
		id, ok := pytestID(test)
		if !ok {
			continue
		}
		text, err := readFile(root, test)
		if err != nil {
			return err
		}
		for file := range refsOf(text, tracked) {
			cov.add(file, id)
		}
	}
	return nil
}
