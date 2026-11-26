// Package globmatch matches a repository-relative file path against a glob in which ** stands for zero or more whole segments
// and every other segment is a path.Match pattern. It is a leaf package: the test map's loader and the tree discovery both read
// globs, and neither can import the other.
package globmatch

import (
	"path"
	"strings"
)

const (
	separator   = "/"
	anySegments = "**"
)

// Match reports whether file matches glob (** is zero or more whole segments).
func Match(glob, file string) bool {
	return matchSegments(strings.Split(glob, separator), strings.Split(file, separator))
}

// matchSegments matches the glob's segments against the file's, a whole ** segment standing for any run of them.
func matchSegments(glob, file []string) bool {
	if len(glob) == 0 {
		return len(file) == 0
	}
	if glob[0] == anySegments {
		for k := 0; k <= len(file); k++ {
			if matchSegments(glob[1:], file[k:]) {
				return true
			}
		}
		return false
	}
	if len(file) == 0 {
		return false
	}
	ok, err := path.Match(glob[0], file[0])
	if err != nil || !ok {
		return false
	}
	return matchSegments(glob[1:], file[1:])
}
