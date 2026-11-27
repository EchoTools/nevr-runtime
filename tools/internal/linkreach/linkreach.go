// Package linkreach says where a symbolic link leads, also when what it names does not exist.
//
// filepath.EvalSymlinks fails on a dangling link, and a check that skips the link then misses what a process can do through it:
// open(2) with O_CREAT on a dangling link creates the file the link names, so a copy of a game install that holds a dangling link
// into the install lets a run create a file in the install (#2918). Reach follows the link's text as that open does.
package linkreach

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

// maxHops is how many links Reach follows before it gives up: the kernel's own limit (MAXSYMLINKS) is 40, so a path through 40 links
// resolves and one through 41 does not.
const maxHops = 40

// Reach returns the path a process that opens p arrives at. It walks the path one component at a time, as the kernel does: a link's
// text is spliced in where the link stands, an absolute text restarts at the root, and a ".." goes up from the place reached so
// far, which has every link before it followed (so "link-to-a-directory/.." is the parent of the directory, not of the link). A
// component that does not exist is joined on as it is: a link that names a missing file leads to where creating it would put it. An
// error is a path through more than maxHops links, or a link that cannot be read.
func Reach(p string) (string, error) {
	abs, err := filepath.Abs(p)
	if err != nil {
		return "", err
	}
	rest := split(abs)
	resolved := string(filepath.Separator)
	hops := 0
	for len(rest) > 0 {
		c := rest[0]
		rest = rest[1:]
		switch c {
		case "", ".":
			continue
		case "..":
			resolved = filepath.Dir(resolved)
			continue
		}
		next := filepath.Join(resolved, c)
		info, err := os.Lstat(next)
		if err != nil {
			if errors.Is(err, fs.ErrNotExist) {
				resolved = next
				continue
			}
			return "", err
		}
		if info.Mode()&fs.ModeSymlink == 0 {
			resolved = next
			continue
		}
		hops++
		if hops > maxHops {
			return "", fmt.Errorf("linkreach: more than %d links on the way from %s", maxHops, p)
		}
		text, err := os.Readlink(next)
		if err != nil {
			return "", err
		}
		if filepath.IsAbs(text) {
			resolved = string(filepath.Separator)
		}
		rest = append(split(text), rest...)
	}
	return resolved, nil
}

// split cuts a path into its components.
func split(p string) []string { return strings.Split(p, string(filepath.Separator)) }
