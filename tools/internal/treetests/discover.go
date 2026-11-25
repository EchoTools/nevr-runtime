// Package treetests derives the test map from the tree, with no committed rows (issue #2881): a file's tests are read from
// the declarations the tree already carries, so adding a test file needs no edit to any index.
package treetests

import (
	"io/fs"
	"path/filepath"
	"slices"
	"strings"
)

// Coverage maps a repository-relative file (slash-separated) to the ids of the tests that cover it.
type Coverage map[string][]string

// The tree the discovery reads, its Go packages, and its pytest directory, all relative to the repository root.
const (
	toolsTree   = "tools"
	pytestTree  = "tools/tests"
	pytestStart = "test_"
	pytestEnd   = ".py"
	goEnd       = ".go"
	testdataDir = "testdata"
)

// Discover reads the tree under root. A Go package is a directory under tools/ that holds .go files; its id is go:<path
// under tools/>, and every .go file in it, test files included, is covered by that id. A pytest file is a test_*.py file
// under tools/tests; its id is pytest:<stem>, and it covers itself. Directories named testdata are not packages.
func Discover(root string) (Coverage, error) {
	cov := Coverage{}
	tools := filepath.Join(root, toolsTree)
	err := filepath.WalkDir(tools, func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			if d.Name() == testdataDir {
				return filepath.SkipDir
			}
			return nil
		}
		if id, ok := pytestID(root, path); ok {
			return cover(cov, root, path, id)
		}
		if !strings.HasSuffix(path, goEnd) {
			return nil
		}
		pkg, err := filepath.Rel(tools, filepath.Dir(path))
		if err != nil {
			return err
		}
		return cover(cov, root, path, "go:"+filepath.ToSlash(pkg))
	})
	if err != nil {
		return cov, err
	}
	return cov, coverRuntimeGlobs(root, cov)
}

// pytestID returns the id of a pytest file: test_<stem>.py directly under tools/tests.
func pytestID(root, path string) (string, bool) {
	name := filepath.Base(path)
	if !strings.HasPrefix(name, pytestStart) || !strings.HasSuffix(name, pytestEnd) {
		return "", false
	}
	dir, err := filepath.Rel(root, filepath.Dir(path))
	if err != nil || filepath.ToSlash(dir) != pytestTree {
		return "", false
	}
	return "pytest:" + strings.TrimSuffix(name, pytestEnd), true
}

// cover records that the file at path is covered by id, once.
func cover(cov Coverage, root, path, id string) error {
	rel, err := filepath.Rel(root, path)
	if err != nil {
		return err
	}
	file := filepath.ToSlash(rel)
	if !slices.Contains(cov[file], id) {
		cov[file] = append(cov[file], id)
	}
	return nil
}
