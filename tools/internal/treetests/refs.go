package treetests

import (
	"path"
	"regexp"
	"strings"
)

// minUniqueBasename is the shortest basename a text can name a file by: a shorter one matches too much (the current map's
// constant of the same name, tools/cmd/test-map/coverage.go).
const minUniqueBasename = 7

// chainRe is a run of quoted parts joined by / or , that may spell a repository path: "docs", "standards", "x.md".
// quotedPartRe takes each part of such a run (the current map's chainRe and quotedPartRe, tools/cmd/test-map/coverage.go).
var (
	chainRe      = regexp.MustCompile(`(?:["'][A-Za-z0-9_.-]+["']\s*[/,]\s*)+["'][A-Za-z0-9_.-]+["']`)
	quotedPartRe = regexp.MustCompile(`["']([A-Za-z0-9_.-]+)["']`)
)

// refsOf returns the tracked files a text names. A file is named by its repository path; or by its basename, when the
// basename is unique among the tracked files and at least minUniqueBasename long, quoted or after a slash; or by a chain of
// quoted parts that spells its path, each suffix of the chain read as a path, and a suffix that is a tracked directory
// naming every file under it.
func refsOf(text string, tracked []string) map[string]bool {
	hit := map[string]bool{}
	known := map[string]bool{}
	baseCount := map[string]int{}
	for _, f := range tracked {
		known[f] = true
		baseCount[path.Base(f)]++
	}
	dirs := trackedDirs(tracked)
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
	for d := range dirs {
		if strings.Contains(text, `"`+d+`"`) || strings.Contains(text, "'"+d+"'") {
			markUnder(d, tracked, hit)
		}
	}
	for _, chain := range chainRe.FindAllString(text, -1) {
		var parts []string
		for _, p := range quotedPartRe.FindAllStringSubmatch(chain, -1) {
			parts = append(parts, p[1])
		}
		for i := range parts {
			p := strings.Join(parts[i:], "/")
			if known[p] {
				hit[p] = true
			} else if dirs[p] {
				markUnder(p, tracked, hit)
			}
		}
	}
	return hit
}

// markUnder adds every tracked file below dir to hit.
func markUnder(dir string, tracked []string, hit map[string]bool) {
	for _, f := range tracked {
		if strings.HasPrefix(f, dir+"/") {
			hit[f] = true
		}
	}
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
// test covers the files it names). The module-import and Go-package clauses are not here yet.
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
