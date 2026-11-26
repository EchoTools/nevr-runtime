// Package treetests derives the test map from the tree, with no committed rows (issue #2881): a file's tests are read from
// the declarations the tree already carries, so adding a test file needs no edit to any index. The files are the tracked
// files of the repository (git ls-files), as the map has always been made from.
package treetests

import (
	"bytes"
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"slices"
	"strings"
)

// Coverage maps a repository-relative file (slash-separated) to the ids of the tests that cover it.
type Coverage map[string][]string

// add records that file is covered by id, once.
func (c Coverage) add(file, id string) {
	if !slices.Contains(c[file], id) {
		c[file] = append(c[file], id)
	}
}

// The tree the discovery reads, its Go packages, and its pytest directory, all relative to the repository root.
const (
	toolsTree   = "tools"
	pytestTree  = "tools/tests"
	pytestStart = "test_"
	pytestEnd   = ".py"
	goEnd       = ".go"
	testdataDir = "testdata"
	gitBinary   = "git"
	nulByte     = "\x00"
)

// Discover reads the tracked files under root (git ls-files) and returns what each file is covered by. A Go package is a
// directory under tools/ that holds tracked .go files; its id is go:<path under tools/>, and every .go file in it, test files
// included, is covered by that id. A pytest test is a test_*.py file directly under tools/tests that defines a test; its id is
// pytest:<stem>, and it covers itself. A test_*.py file that defines none is a fixture, covered by the tests that import it
// (pytest.go). Directories named testdata are not packages.
func Discover(root string) (Coverage, error) {
	tracked, err := trackedFiles(root)
	if err != nil {
		return nil, err
	}
	cov := Coverage{}
	if err := coverGoPackages(root, tracked, cov); err != nil {
		return nil, err
	}
	if err := coverRuntimeGlobs(root, tracked, cov); err != nil {
		return nil, err
	}
	if err := coverPytest(root, tracked, cov); err != nil {
		return nil, err
	}
	if err := coverLogRules(root, tracked, cov); err != nil {
		return nil, err
	}
	coverFixed(tracked, cov)
	applyDocumentRule(tracked, cov)
	return cov, nil
}

// trackedFiles lists the files git tracks under root, repository-relative and slash-separated.
func trackedFiles(root string) ([]string, error) {
	cmd := exec.Command(gitBinary, "-C", root, "ls-files", "-z")
	var out bytes.Buffer
	cmd.Stdout = &out
	if err := cmd.Run(); err != nil {
		return nil, err
	}
	var files []string
	for _, f := range strings.Split(out.String(), nulByte) {
		if f != "" {
			files = append(files, filepath.ToSlash(f))
		}
	}
	return files, nil
}

// goPackageFile reports whether file is a Go source under tools/ outside any testdata directory.
func goPackageFile(file string) bool {
	if !strings.HasPrefix(file, toolsTree+"/") || !strings.HasSuffix(file, goEnd) {
		return false
	}
	return !slices.Contains(strings.Split(file, "/"), testdataDir)
}

// pytestID returns the id of a pytest file: test_<stem>.py directly under tools/tests.
func pytestID(file string) (string, bool) {
	name := path.Base(file)
	if !strings.HasPrefix(name, pytestStart) || !strings.HasSuffix(name, pytestEnd) || path.Dir(file) != pytestTree {
		return "", false
	}
	return "pytest:" + strings.TrimSuffix(name, pytestEnd), true
}

// readFile reads a tracked file under root.
func readFile(root, file string) (string, error) {
	b, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(file)))
	return string(b), err
}
