// Package treetests derives the test map from the tree, with no committed rows (nevr-pm order J1104): a file's tests are
// read from the declarations the tree already carries, so adding a test file needs no edit to any index.
package treetests

import (
	"io/fs"
	"path/filepath"
	"slices"
	"strings"
)

// Coverage maps a repository-relative file (slash-separated) to the ids of the tests that cover it.
type Coverage map[string][]string

// goTree is the directory whose Go packages are tests: a package's id is its path under it, as the map writes go:<pkg>.
const goTree = "tools"

// Discover reads the tree under root. A Go package is a directory under tools/ that holds .go files; its id is go:<path
// under tools/>, and every .go file in it, test files included, is covered by that id. Directories named testdata are not
// packages.
func Discover(root string) (Coverage, error) {
	cov := Coverage{}
	tools := filepath.Join(root, goTree)
	err := filepath.WalkDir(tools, func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			if d.Name() == "testdata" {
				return filepath.SkipDir
			}
			return nil
		}
		if !strings.HasSuffix(path, ".go") {
			return nil
		}
		rel, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		pkg, err := filepath.Rel(tools, filepath.Dir(path))
		if err != nil {
			return err
		}
		id := "go:" + filepath.ToSlash(pkg)
		file := filepath.ToSlash(rel)
		if !slices.Contains(cov[file], id) {
			cov[file] = append(cov[file], id)
		}
		return nil
	})
	return cov, err
}
