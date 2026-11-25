// Package cmakeglob is the one rule for a runtime source's build registration through its directory's CMake glob: the
// directory's CMakeLists.txt globs its .cpp files into nevr_runtime with CONFIGURE_DEPENDS, the file is in that directory,
// no REMOVE_ITEM line names it, and the top CMakeLists.txt adds the directory. The Python wiring tests carry the same rule
// in tools/tests/test_runtime_lifecycle_invariants.py; keep the two in step.
package cmakeglob

import (
	"fmt"
	"path"
	"regexp"
	"strings"
)

// TopCMake is the runtime's top CMake file, which adds each directory with add_subdirectory.
const TopCMake = "src/runtime/CMakeLists.txt"

// Problems returns one line for each reason file (a name in the directory of cmakePath) is not built into nevr_runtime by
// that directory's glob. cmakePath is the directory's CMakeLists.txt, relative to the repository root. read returns a
// repository file's text and whether it exists. Nothing is returned when the file is registered.
func Problems(read func(rel string) (string, bool), cmakePath, file string) []string {
	dir := path.Dir(cmakePath)
	name := path.Base(dir)
	var problems []string
	dirText, ok := read(cmakePath)
	if !ok {
		problems = append(problems, cmakePath+" does not exist")
	}
	dirCode := cmakeCode(dirText)
	glob := regexp.MustCompile(`file\(\s*GLOB\s+(\w+)\s+CONFIGURE_DEPENDS\s+"\$\{CMAKE_CURRENT_SOURCE_DIR\}/\*\.cpp"\s*\)`)
	if m := glob.FindStringSubmatch(dirCode); m == nil {
		problems = append(problems, cmakePath+" does not glob *.cpp with CONFIGURE_DEPENDS")
	} else {
		// The glob must reach nevr_runtime: a target_sources(nevr_runtime PRIVATE ...) line names the glob's variable.
		feeds := regexp.MustCompile(`target_sources\(\s*nevr_runtime\s+PRIVATE[^)]*\$\{` + regexp.QuoteMeta(m[1]) + `\}`)
		if !feeds.MatchString(dirCode) {
			problems = append(problems, fmt.Sprintf("%s does not feed %s to nevr_runtime (target_sources(nevr_runtime PRIVATE ${%s}))", cmakePath, m[1], m[1]))
		}
	}
	if _, ok := read(dir + "/" + file); !ok {
		problems = append(problems, dir+"/"+file+" does not exist")
	}
	for _, line := range strings.Split(dirCode, "\n") {
		if strings.Contains(line, "REMOVE_ITEM") && strings.Contains(line, "/"+file+"\"") {
			problems = append(problems, fmt.Sprintf("%s excludes %s", cmakePath, file))
		}
	}
	top, _ := read(TopCMake)
	adds := regexp.MustCompile(`(?m)^\s*add_subdirectory\(\s*` + regexp.QuoteMeta(name) + `\s*\)`)
	if !adds.MatchString(cmakeCode(top)) {
		problems = append(problems, fmt.Sprintf("%s does not add_subdirectory(%s)", TopCMake, name))
	}
	return problems
}

// cmakeCode is CMake text without its # comments, so prose cannot satisfy a check.
func cmakeCode(text string) string {
	lines := strings.Split(text, "\n")
	for i, l := range lines {
		if j := strings.Index(l, "#"); j >= 0 {
			lines[i] = l[:j]
		}
	}
	return strings.Join(lines, "\n")
}
