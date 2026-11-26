// Package treetests derives the test map from the tree, with no committed rows (issue #2881): a file's tests are read from
// the declarations the tree already carries, so adding a test file needs no edit to any index. The files are the tracked
// files of the repository (git ls-files), as the map has always been made from.
package treetests

import (
	"archive/tar"
	"bytes"
	"errors"
	"fmt"
	"io"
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
	exportDirMode = 0o755
	toolsTree     = "tools"
	pytestTree    = "tools/tests"
	pytestStart   = "test_"
	pytestEnd     = ".py"
	goEnd         = ".go"
	testdataDir   = "testdata"
	gitBinary     = "git"
	nulByte       = "\x00"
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
	return discover(root, tracked)
}

// discover covers the given tracked files of the tree under root.
func discover(root string, tracked []string) (Coverage, error) {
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
	return existing(root, files), nil
}

// existing keeps the files that are there under root. git ls-files lists a file deleted from the working tree and not yet
// staged, and a submodule's path may be empty; neither has anything to read.
func existing(root string, files []string) []string {
	var out []string
	for _, f := range files {
		if _, err := os.Lstat(filepath.Join(root, filepath.FromSlash(f))); err == nil {
			out = append(out, f)
		}
	}
	return out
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

// DiscoverAt is Discover for the tree at rev of the repository repo: it exports the tree into dir (an empty directory the
// caller makes and removes) and reads it there. A file that is gone from the working tree is covered as it was at rev, so the
// deletion of a file selects what the file selected.
func DiscoverAt(repo, rev, dir string) (Coverage, error) {
	cmd := exec.Command(gitBinary, "-C", repo, "ls-tree", "-r", "-z", "--name-only", rev)
	var out bytes.Buffer
	cmd.Stdout = &out
	if err := cmd.Run(); err != nil {
		return nil, fmt.Errorf("listing the tree at %s: %w", rev, err)
	}
	var tracked []string
	for _, f := range strings.Split(out.String(), nulByte) {
		if f != "" {
			tracked = append(tracked, filepath.ToSlash(f))
		}
	}
	if err := exportTree(repo, rev, dir); err != nil {
		return nil, err
	}
	return discover(dir, tracked)
}

// exportTree writes the files of the tree at rev of repo into dir: regular files, directories and symbolic links, as git
// archive gives them.
func exportTree(repo, rev, dir string) error {
	cmd := exec.Command(gitBinary, "-C", repo, "archive", "--format=tar", rev)
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		return err
	}
	if err := cmd.Start(); err != nil {
		return err
	}
	tr := tar.NewReader(stdout)
	for {
		h, err := tr.Next()
		if errors.Is(err, io.EOF) {
			break
		}
		if err != nil {
			_ = cmd.Wait()
			return fmt.Errorf("reading the archive of %s: %w", rev, err)
		}
		if !filepath.IsLocal(h.Name) {
			_ = cmd.Wait()
			return fmt.Errorf("the archive of %s holds a path outside its tree: %q", rev, h.Name)
		}
		target := filepath.Join(dir, filepath.FromSlash(h.Name))
		switch h.Typeflag {
		case tar.TypeDir:
			err = os.MkdirAll(target, exportDirMode)
		case tar.TypeReg:
			if err = os.MkdirAll(filepath.Dir(target), exportDirMode); err == nil {
				err = writeExported(target, tr)
			}
		case tar.TypeSymlink:
			if err = os.MkdirAll(filepath.Dir(target), exportDirMode); err == nil {
				err = os.Symlink(h.Linkname, target)
			}
		}
		if err != nil {
			_ = cmd.Wait()
			return err
		}
	}
	return cmd.Wait()
}

// writeExported writes one file of the archive.
func writeExported(target string, r io.Reader) error {
	f, err := os.Create(target)
	if err != nil {
		return err
	}
	if _, err := io.Copy(f, r); err != nil {
		_ = f.Close()
		return err
	}
	return f.Close()
}
