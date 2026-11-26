package treetests

import (
	"errors"
	"go/build"
	"io/fs"
	"path"
	"path/filepath"
	"slices"
	"strings"
)

// The module's go.mod and go.sum, which every Go package covers, and the keyword that names the module in go.mod.
const (
	goModFile     = "tools/go.mod"
	goSumFile     = "tools/go.sum"
	moduleKeyword = "module "
	testdataTree  = "/testdata/"
)

// goID is the id of the Go package at rel, its path under tools/.
func goID(rel string) string {
	return "go:" + rel
}

// goModule returns the module path tools/go.mod names, or "" when the tree has no go.mod.
func goModule(root string) (string, error) {
	text, err := readFile(root, goModFile)
	if errors.Is(err, fs.ErrNotExist) {
		return "", nil
	}
	if err != nil {
		return "", err
	}
	for _, line := range strings.Split(text, "\n") {
		if name, ok := strings.CutPrefix(strings.TrimSpace(line), moduleKeyword); ok {
			return strings.TrimSpace(name), nil
		}
	}
	return "", nil
}

// coverGoPackages covers each Go package's directory, testdata included, with the package's id and with the id of each package
// that depends on it, transitively. The Go files of a package that name a tracked file cover it. go.mod and go.sum are covered by
// every package. This is the goPackages rule of the current map (tools/cmd/test-map/coverage.go), which reads go list's Deps; here
// the imports are read from the package's files, with the host's build constraints, so no toolchain runs.
func coverGoPackages(root string, tracked []string, cov Coverage) error {
	module, err := goModule(root)
	if err != nil {
		return err
	}
	dirOf := map[string]string{}
	for _, f := range tracked {
		if goPackageFile(f) {
			dirOf[path.Dir(strings.TrimPrefix(f, toolsTree+"/"))] = path.Dir(f)
		}
	}
	direct := map[string][]string{}
	for rel, dir := range dirOf {
		if module == "" {
			break
		}
		p, err := build.Default.ImportDir(filepath.Join(root, filepath.FromSlash(dir)), 0)
		var noGo *build.NoGoError
		if errors.As(err, &noGo) {
			continue
		}
		if err != nil {
			return err
		}
		for _, imp := range p.Imports {
			if dep, ok := strings.CutPrefix(imp, module+"/"); ok {
				direct[rel] = append(direct[rel], dep)
			}
		}
	}
	rdeps := map[string]map[string]bool{}
	for rel := range dirOf {
		for dep := range transitiveDeps(rel, direct) {
			if rdeps[dep] == nil {
				rdeps[dep] = map[string]bool{}
			}
			rdeps[dep][rel] = true
		}
	}
	for rel, dir := range dirOf {
		ids := []string{goID(rel)}
		for r := range rdeps[rel] {
			ids = append(ids, goID(r))
		}
		var text strings.Builder
		for _, f := range tracked {
			if path.Dir(f) == dir || strings.HasPrefix(f, dir+testdataTree) {
				for _, id := range ids {
					cov.add(f, id)
				}
			}
			if path.Dir(f) == dir && strings.HasSuffix(f, goEnd) {
				t, err := readFile(root, f)
				if err != nil {
					return err
				}
				text.WriteString(t)
			}
		}
		for h := range refsOf(text.String(), tracked) {
			cov.add(h, goID(rel))
		}
	}
	for _, f := range []string{goModFile, goSumFile} {
		if !slices.Contains(tracked, f) {
			continue
		}
		for rel := range dirOf {
			cov.add(f, goID(rel))
		}
	}
	return nil
}

// transitiveDeps returns the packages rel depends on, directly or through other packages.
func transitiveDeps(rel string, direct map[string][]string) map[string]bool {
	seen := map[string]bool{}
	stack := slices.Clone(direct[rel])
	for len(stack) > 0 {
		d := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		if seen[d] {
			continue
		}
		seen[d] = true
		stack = append(stack, direct[d]...)
	}
	return seen
}
