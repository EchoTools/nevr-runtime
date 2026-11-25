package treetests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// The runtime's source directories each have one CMakeLists.txt that globs their sources (issue #2881, the form built by the
// cmake-discovery tranches): file(GLOB <VAR> CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/<pattern>") and, for an excluded
// file, list(REMOVE_ITEM <VAR> "${CMAKE_CURRENT_SOURCE_DIR}/<file>"). A .cpp the glob matches and no REMOVE_ITEM excludes is
// compiled into nevr_runtime, so it is covered by the build.
var (
	globLine   = regexp.MustCompile(`file\(GLOB\s+(\w+)\s+CONFIGURE_DEPENDS\s+"\$\{CMAKE_CURRENT_SOURCE_DIR\}/([^"]+)"\)`)
	removeLine = regexp.MustCompile(`list\(REMOVE_ITEM\s+(\w+)\s+"\$\{CMAKE_CURRENT_SOURCE_DIR\}/([^"]+)"\)`)
)

const (
	runtimeTree = "src/runtime"
	directoryCM = "CMakeLists.txt"
	buildID     = "build"
	sourceEnd   = ".cpp"
)

// coverRuntimeGlobs covers each compiled source that a runtime directory's CMakeLists globs, minus its excluded files.
func coverRuntimeGlobs(root string, cov Coverage) error {
	entries, err := os.ReadDir(filepath.Join(root, runtimeTree))
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	for _, e := range entries {
		if !e.IsDir() {
			continue
		}
		dir := filepath.Join(root, runtimeTree, e.Name())
		text, err := os.ReadFile(filepath.Join(dir, directoryCM))
		if os.IsNotExist(err) {
			continue
		}
		if err != nil {
			return err
		}
		if err := coverDirectory(root, dir, string(text), cov); err != nil {
			return err
		}
	}
	return nil
}

// coverDirectory covers the sources one directory's CMakeLists text globs.
func coverDirectory(root, dir, text string, cov Coverage) error {
	excluded := map[string]map[string]bool{}
	for _, m := range removeLine.FindAllStringSubmatch(text, -1) {
		if excluded[m[1]] == nil {
			excluded[m[1]] = map[string]bool{}
		}
		excluded[m[1]][m[2]] = true
	}
	for _, m := range globLine.FindAllStringSubmatch(text, -1) {
		variable, pattern := m[1], m[2]
		if !strings.HasSuffix(pattern, sourceEnd) {
			continue // headers in a directory's list are for the IDE; no compile reads them through it
		}
		matches, err := filepath.Glob(filepath.Join(dir, pattern))
		if err != nil {
			return err
		}
		for _, path := range matches {
			if excluded[variable][filepath.Base(path)] {
				continue
			}
			if err := cover(cov, root, path, buildID); err != nil {
				return err
			}
		}
	}
	return nil
}
