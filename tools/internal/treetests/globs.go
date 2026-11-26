package treetests

import (
	"path"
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
	// secondGroup is the second capture group of the globLine and excludeLine matches below.
	secondGroup = 2
)

// coverRuntimeGlobs covers each compiled source that a runtime directory's CMakeLists globs, minus its excluded files. The
// sources are the tracked files of that directory, so an untracked file is not a source.
func coverRuntimeGlobs(root string, tracked []string, cov Coverage) error {
	for _, file := range tracked {
		if path.Base(file) != directoryCM {
			continue
		}
		dir := path.Dir(file)
		// only a directory directly under src/runtime has the one file this reads
		if !strings.HasPrefix(dir, runtimeTree+"/") || strings.Contains(strings.TrimPrefix(dir, runtimeTree+"/"), "/") {
			continue
		}
		text, err := readFile(root, file)
		if err != nil {
			return err
		}
		coverDirectory(dir, text, tracked, cov)
	}
	return nil
}

// coverDirectory covers the tracked sources one directory's CMakeLists text globs.
func coverDirectory(dir, text string, tracked []string, cov Coverage) {
	excluded := map[string]map[string]bool{}
	for _, m := range removeLine.FindAllStringSubmatch(text, -1) {
		if excluded[m[1]] == nil {
			excluded[m[1]] = map[string]bool{}
		}
		excluded[m[1]][m[secondGroup]] = true
	}
	for _, m := range globLine.FindAllStringSubmatch(text, -1) {
		variable, pattern := m[1], m[secondGroup]
		if !strings.HasSuffix(pattern, sourceEnd) {
			continue // headers in a directory's list are for the IDE; no compile reads them through it
		}
		for _, file := range tracked {
			if path.Dir(file) != dir {
				continue
			}
			name := path.Base(file)
			if ok, _ := path.Match(pattern, name); !ok || excluded[variable][name] {
				continue
			}
			cov.add(file, buildID)
		}
	}
}
