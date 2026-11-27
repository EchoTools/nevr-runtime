package treetests

import (
	"path"
	"regexp"
	"strings"
	"sync"
)

// minUniqueBasename is the shortest basename a text can name a file by: a shorter one matches too much (the current map's
// constant of the same name, tools/cmd/test-map/coverage.go).
const minUniqueBasename = 7

// chainRe is a run of quoted parts joined by / or , that may spell a repository path: "docs", "standards", "x.md".
// quotedPartRe takes each part of such a run (the current map's chainRe and quotedPartRe, tools/cmd/test-map/coverage.go).
var (
	chainRe      = regexp.MustCompile(`(?:["'][A-Za-z0-9_.-]+["']\s*[/,]\s*)+["'][A-Za-z0-9_.-]+["']`)
	quotedPartRe = regexp.MustCompile(`["']([A-Za-z0-9_.-]+)["']`)
)

// refsOf returns the tracked files a text names. A file is named by its repository path; or by its basename, when the
// basename is unique among the tracked files and at least minUniqueBasename long, quoted or after a slash; or by a chain of
// quoted parts that spells its path, each suffix of the chain read as a path, and a suffix that is a tracked directory
// naming every file under it; a quoted tracked directory names every file under it too. The paths, basenames and directories are
// looked for in one pass of the text (a refIndex, shared by every text read of the same tracked files), not one scan of the text
// for each of them.
func refsOf(text string, tracked []string) map[string]bool {
	idx := indexFor(tracked)
	hit := map[string]bool{}
	idx.matcher.scan(text, func(a int32) {
		act := idx.actions[a]
		if act.dir == "" {
			hit[act.file] = true
			return
		}
		for _, f := range idx.under[act.dir] {
			hit[f] = true
		}
	})
	for _, chain := range chainRe.FindAllString(text, -1) {
		var parts []string
		for _, p := range quotedPartRe.FindAllStringSubmatch(chain, -1) {
			parts = append(parts, p[1])
		}
		for i := range parts {
			p := strings.Join(parts[i:], "/")
			if idx.known[p] {
				hit[p] = true
			} else if files, ok := idx.under[p]; ok {
				for _, f := range files {
					hit[f] = true
				}
			}
		}
	}
	return hit
}

// refAction is what a pattern found in a text names: one tracked file, or every tracked file below one directory.
type refAction struct {
	file, dir string
}

// refIndex is the tracked files of a tree prepared to be looked for in texts: the matcher of every pattern that names a file or a
// directory, what each pattern names, the set of tracked paths, and the tracked files below each directory that has a slash.
type refIndex struct {
	tracked []string
	matcher *automaton
	actions []refAction
	known   map[string]bool
	under   map[string][]string
}

// newRefIndex prepares the tracked files. The patterns are each path; for a file whose basename is unique and long enough, the
// quoted basename in either quote and the basename after a slash; and for each directory with a slash in its path, the quoted
// directory in either quote.
func newRefIndex(tracked []string) *refIndex {
	idx := &refIndex{tracked: tracked, known: map[string]bool{}, under: map[string][]string{}}
	baseCount := map[string]int{}
	for _, f := range tracked {
		idx.known[f] = true
		baseCount[path.Base(f)]++
		for d := path.Dir(f); strings.Contains(d, "/"); d = path.Dir(d) {
			idx.under[d] = append(idx.under[d], f)
		}
	}
	b := newAutomatonBuilder()
	add := func(pattern string, a refAction) {
		idx.actions = append(idx.actions, a)
		b.add(pattern, int32(len(idx.actions)-1))
	}
	for _, f := range tracked {
		add(f, refAction{file: f})
		base := path.Base(f)
		if baseCount[base] == 1 && len(base) >= minUniqueBasename {
			add(`"`+base+`"`, refAction{file: f})
			add("'"+base+"'", refAction{file: f})
			add("/"+base, refAction{file: f})
		}
	}
	for d := range idx.under {
		add(`"`+d+`"`, refAction{dir: d})
		add("'"+d+"'", refAction{dir: d})
	}
	idx.matcher = b.build()
	return idx
}

// The last index built: the stages of one discovery all read the same tracked slice, so they share one index. A different slice
// (another tree, as the tests make) builds its own.
var (
	indexMu   sync.Mutex
	indexLast *refIndex
)

// indexFor returns the index of the tracked files, building it when the last one was built for another slice. The cache is keyed
// by the slice, not by its contents: a caller must not change a slice it has passed to refsOf.
func indexFor(tracked []string) *refIndex {
	indexMu.Lock()
	defer indexMu.Unlock()
	if indexLast != nil && len(indexLast.tracked) == len(tracked) && (len(tracked) == 0 || &indexLast.tracked[0] == &tracked[0]) {
		return indexLast
	}
	indexLast = newRefIndex(tracked)
	return indexLast
}
