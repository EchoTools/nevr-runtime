// Package patchwiring holds the wiring check of ADR 0034 rule 1 (the PC byte write, #1774): a write into game memory on PC
// goes through the hook manager's PatchBytes (src/runtime/hook/patching.h), never through a raw ProcessMemcpy, ApplyPatch
// or WriteProcessMemory call outside src/runtime/hook/.
package patchwiring

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// rawWrite matches a call that writes memory without the hook manager.
var rawWrite = regexp.MustCompile(`\b(ProcessMemcpy|ApplyPatch|WriteProcessMemory)\s*\(`)

// allowed is the raw writes the check lets stand, by file, each with the number of calls it allows. It is empty: the one
// call it named (drone_observers.cpp, #2977) is gone from origin/main, so the entry was removed. An entry added later
// names the issue that removes it; TestTheAllowlistIsStillNeeded fails once the file no longer makes the call.
var allowed = map[string]int{}

// repoRoot is the checkout: this package is tools/internal/patchwiring.
func repoRoot(t *testing.T) string {
	t.Helper()
	wd, err := os.Getwd()
	if err != nil {
		t.Fatal(err)
	}
	root := filepath.Join(wd, "..", "..", "..")
	if _, err := os.Stat(filepath.Join(root, "tools", "go.mod")); err != nil {
		t.Fatalf("%s is not the repository root: %v", root, err)
	}
	return root
}

// blank returns src with every comment and every string or character literal's text replaced by spaces, keeping each
// newline, so a match's line number is the line in the file and prose or a string cannot satisfy or trip the check.
func blank(src string) string {
	out := []byte(src)
	const (
		code = iota
		lineComment
		blockComment
		literal
	)
	state := code
	var quote byte
	for i := 0; i < len(src); i++ {
		c := src[i]
		next := byte(0)
		if i+1 < len(src) {
			next = src[i+1]
		}
		switch state {
		case code:
			switch {
			case c == '/' && next == '/':
				state = lineComment
				out[i], out[i+1] = ' ', ' '
				i++
			case c == '/' && next == '*':
				state = blockComment
				out[i], out[i+1] = ' ', ' '
				i++
			case c == '"' || c == '\'':
				state = literal
				quote = c
			}
		case lineComment:
			if c == '\n' {
				state = code
			} else {
				out[i] = ' '
			}
		case blockComment:
			switch {
			case c == '*' && next == '/':
				out[i], out[i+1] = ' ', ' '
				i++
				state = code
			case c != '\n':
				out[i] = ' '
			}
		case literal:
			switch {
			case c == '\\' && i+1 < len(src):
				out[i], out[i+1] = ' ', ' '
				i++
			case c == quote:
				state = code
			case c != '\n':
				out[i] = ' '
			}
		}
	}
	return string(out)
}

type site struct {
	file string
	line int
	call string
}

// managerFiles are the manager's own files: the copy primitive and the manager itself, which the rule does not reach
// (ADR 0034, "Finding a violation": the manager's own files are out of scope). Every other file under src/runtime/hook/
// is a consumer of the manager and is checked.
var managerFiles = map[string]bool{
	"src/runtime/hook/patching.h":       true,
	"src/runtime/hook/process_memory.h": true,
	"src/runtime/hook/write_ranges.h":   true,
	"src/runtime/hook/hook_guard.cpp":   true,
	"src/runtime/hook/hook_guard.h":     true,
	"src/core/hooking.h":                true,
}

// rawWriteSites lists every raw write call in the checkout's src/ tree, outside the manager's own files, the tests and
// the Quest tree (Quest writes game memory through the sentinel's GOT manager, ADR 0034 rule 1 on Quest).
func rawWriteSites(t *testing.T, root string) []site {
	t.Helper()
	var sites []site
	err := filepath.WalkDir(filepath.Join(root, "src"), func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		rel = filepath.ToSlash(rel)
		if d.IsDir() {
			if d.Name() == "tests" || rel == "src/quest" {
				return filepath.SkipDir
			}
			return nil
		}
		switch filepath.Ext(path) {
		case ".cpp", ".cc", ".h", ".hpp":
		default:
			return nil
		}
		if managerFiles[rel] {
			return nil
		}
		b, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		text := blank(string(b))
		for _, m := range rawWrite.FindAllStringSubmatchIndex(text, -1) {
			line := strings.Count(text[:m[0]], "\n") + 1
			sites = append(sites, site{file: rel, line: line, call: text[m[2]:m[3]]})
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	sort.Slice(sites, func(i, j int) bool {
		if sites[i].file != sites[j].file {
			return sites[i].file < sites[j].file
		}
		return sites[i].line < sites[j].line
	})
	return sites
}

func countByFile(sites []site) map[string]int {
	counts := map[string]int{}
	for _, s := range sites {
		counts[s.file]++
	}
	return counts
}

func TestEveryPCWriteGoesThroughThePatchManager(t *testing.T) {
	sites := rawWriteSites(t, repoRoot(t))
	counts := countByFile(sites)
	var failures []string
	for _, s := range sites {
		if counts[s.file] <= allowed[s.file] {
			continue
		}
		failures = append(failures, fmt.Sprintf(
			"%s:%d: %s( writes game memory outside the hook manager (ADR 0034 rule 1, #1774); route the write through PatchBytes",
			s.file, s.line, s.call))
	}
	for _, f := range failures {
		t.Error(f)
	}
}

func TestTheAllowlistIsStillNeeded(t *testing.T) {
	counts := countByFile(rawWriteSites(t, repoRoot(t)))
	for file, n := range allowed {
		if counts[file] != n {
			t.Errorf("%s allows %d raw write(s) and has %d: remove or update its allowlist entry", file, n, counts[file])
		}
	}
}

func TestTheScannerSeesACallAndNotProseOrAString(t *testing.T) {
	const src = `// ProcessMemcpy(prose, only) in a line comment
/* ApplyPatch(block, comment) */
const char* s = "WriteProcessMemory(string, literal)";
void F() {
  ProcessMemcpy(dest, src, n);
  ApplyPatch(offset, data, size);
}
`
	text := blank(src)
	matches := rawWrite.FindAllStringSubmatchIndex(text, -1)
	if len(matches) != 2 {
		t.Fatalf("want the two calls on lines 5 and 6, got %d matches in:\n%s", len(matches), text)
	}
	if line := strings.Count(text[:matches[0][0]], "\n") + 1; line != 5 {
		t.Errorf("ProcessMemcpy is on line 5 of the snippet, the scanner says %d", line)
	}
}
