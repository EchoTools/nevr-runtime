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
	for d := range trackedDirs(tracked) {
		if strings.Contains(text, `"`+d+`"`) || strings.Contains(text, "'"+d+"'") {
			for _, f := range tracked {
				if strings.HasPrefix(f, d+"/") {
					hit[f] = true
				}
			}
		}
	}
	return hit
}

// trackedDirs is every directory of a tracked file that has a slash in its path (the generator's trackedDirs).
func trackedDirs(tracked []string) map[string]bool {
	dirs := map[string]bool{}
	for _, f := range tracked {
		for d := path.Dir(f); strings.Contains(d, "/"); d = path.Dir(d) {
			dirs[d] = true
		}
	}
	return dirs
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
