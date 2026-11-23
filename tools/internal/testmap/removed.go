package testmap

import (
	"fmt"
	"strings"
)

// Deletion is what a change took out of the tree: the paths it deleted (in its diff and no longer on disk), and a way
// to ask whether a directory still holds a Go source file.
type Deletion struct {
	Paths map[string]bool
	HasGo func(dir string) bool
}

// goRoot and pytestDir are where the tools' Go packages and pytest files live (see the id forms in the package comment).
const (
	goRoot      = "tools" + pathSeparator
	pytestDir   = "tools" + pathSeparator + "tests" + pathSeparator
	pytestExt   = ".py"
	listedFiles = 3 // how many of a gtest id's files the reason names before it says how many more
)

// Removed says whether the change removed the test id itself, and why in words for the line the run prints. A removed
// id is never run: its program is gone, so it could only fail. A path the change deleted that is not the id's own
// leaves the id planned, so deleting a source file still runs its tests. The id's own files are:
//
//   - pytest:<name>: the file tools/tests/<name>.py. Deleted, the id is removed.
//   - go:<package>: the package directory tools/<package>. The directory holds no Go file any more and the change deleted a
//     path under it: removed.
//   - gtest:<binary>: the map does not name a binary's own source, only every file that binary reads (its inputs and
//     their headers), so the id's files are every file any of maps lists for it. Removed only when the change
//     deleted every one of them: a binary with a file left is still built from something.
//
// Any other id (a target of the map, a just recipe) is never removed.
func Removed(id string, del Deletion, maps ...*Map) (string, bool) {
	kind, name, ok := strings.Cut(id, kindSeparator)
	if !ok || name == "" {
		return "", false
	}
	switch kind {
	case KindPytest:
		file := pytestDir + name + pytestExt
		if del.Paths[file] {
			return "its test file " + file + " was deleted by this change", true
		}
	case KindGo:
		dir := goRoot + name
		if del.HasGo(dir) {
			return "", false
		}
		for p := range del.Paths {
			if strings.HasPrefix(p, dir+pathSeparator) {
				return "its package directory " + dir + " has no Go file left after this change", true
			}
		}
	case KindGTest:
		files := map[string]bool{}
		for _, m := range maps {
			for _, c := range m.Components {
				for f, tests := range c.Files {
					for _, t := range tests {
						if t == id {
							files[f] = true
						}
					}
				}
			}
		}
		if len(files) == 0 {
			return "", false
		}
		list := sortedKeys(files)
		for _, f := range list {
			if !del.Paths[f] {
				return "", false
			}
		}
		shown := list
		more := ""
		if len(shown) > listedFiles {
			more = fmt.Sprintf(" and %d more", len(shown)-listedFiles)
			shown = shown[:listedFiles]
		}
		return fmt.Sprintf("every file the map ties to it (%s%s) was deleted by this change", strings.Join(shown, ", "), more), true
	}
	return "", false
}
