package main

import (
	"bufio"
	"bytes"
	"fmt"
	"io"
	"os/exec"
	"regexp"
	"strconv"
	"strings"
)

// repo reads one repository through git objects only: nothing is checked out, so a report names exactly the tree of
// the rev it was run on, whatever the working tree holds.
type repo struct{ dir string }

// git runs git -C dir with args and returns its standard output, or an error that carries git's own output.
func (r repo) git(args ...string) (string, error) {
	cmd := exec.Command("git", append([]string{"-C", r.dir}, args...)...)
	var out, errb bytes.Buffer
	cmd.Stdout, cmd.Stderr = &out, &errb
	if err := cmd.Run(); err != nil {
		return "", fmt.Errorf("git %s: %v: %s", strings.Join(args, " "), err, strings.TrimSpace(errb.String()))
	}
	return out.String(), nil
}

// resolve turns a rev into its full commit id; a rev that names no commit is an error.
func (r repo) resolve(rev string) (string, error) {
	out, err := r.git("rev-parse", "--verify", "--quiet", rev+"^{commit}")
	if err != nil {
		return "", fmt.Errorf("%q names no commit in %s", rev, r.dir)
	}
	return strings.TrimSpace(out), nil
}

// blobEntry is one file of a tree: its path and blob id.
type blobEntry struct{ path, blob string }

// lsTree lists the files under paths at rev, sorted by path (git's own order), each with its blob id.
func (r repo) lsTree(rev string, paths ...string) ([]blobEntry, error) {
	out, err := r.git(append([]string{"ls-tree", "-r", "--full-tree", rev, "--"}, paths...)...)
	if err != nil {
		return nil, err
	}
	var entries []blobEntry
	for _, line := range strings.Split(strings.TrimRight(out, "\n"), "\n") {
		if line == "" {
			continue
		}
		meta, path, ok := strings.Cut(line, "\t")
		fields := strings.Fields(meta)
		if !ok || len(fields) != lsTreeFields || fields[fieldType] != "blob" {
			continue
		}
		entries = append(entries, blobEntry{path: path, blob: fields[fieldThird]})
	}
	return entries, nil
}

// An ls-tree line has lsTreeFields space-separated fields before its tab (mode, type, object id), and a cat-file
// --batch header as many (object id, type, size): the type is at fieldType, the object id or size at fieldThird.
const (
	lsTreeFields = 3
	fieldType    = 1
	fieldThird   = 2
)

// readBlobs returns the contents of each blob id, read with one git cat-file --batch.
func (r repo) readBlobs(ids []string) (map[string][]byte, error) {
	cmd := exec.Command("git", "-C", r.dir, "cat-file", "--batch")
	cmd.Stdin = strings.NewReader(strings.Join(ids, "\n") + "\n")
	var errb bytes.Buffer
	cmd.Stderr = &errb
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, err
	}
	out := map[string][]byte{}
	br := bufio.NewReader(stdout)
	for range ids {
		header, err := br.ReadString('\n')
		if err != nil {
			return nil, fmt.Errorf("git cat-file --batch: %v: %s", err, errb.String())
		}
		f := strings.Fields(header)
		if len(f) != lsTreeFields || f[fieldType] != "blob" {
			return nil, fmt.Errorf("git cat-file --batch: unexpected header %q", strings.TrimSpace(header))
		}
		n, err := strconv.Atoi(f[fieldThird])
		if err != nil {
			return nil, err
		}
		body := make([]byte, n+1) // the body and git's trailing newline
		if _, err := io.ReadFull(br, body); err != nil {
			return nil, err
		}
		out[f[0]] = body[:n]
	}
	if err := cmd.Wait(); err != nil {
		return nil, fmt.Errorf("git cat-file --batch: %v: %s", err, errb.String())
	}
	return out, nil
}

// grepFiles lists the files at rev under paths whose text matches the extended regular expression pattern.
func (r repo) grepFiles(rev, pattern string, paths ...string) ([]string, error) {
	cmd := exec.Command("git", append([]string{"-C", r.dir, "grep", "-l", "-E", "-e", pattern, rev, "--"}, paths...)...)
	out, err := cmd.Output()
	if err != nil {
		var ee *exec.ExitError
		if asExit(err, &ee) && ee.ExitCode() == 1 { // git grep: exit 1 is "no match"
			return nil, nil
		}
		return nil, fmt.Errorf("git grep %s: %v", pattern, err)
	}
	var files []string
	for _, l := range strings.Split(strings.TrimSpace(string(out)), "\n") {
		if l != "" {
			files = append(files, strings.TrimPrefix(l, rev+":"))
		}
	}
	return files, nil
}

var reBlameHeader = regexp.MustCompile(`^([0-9a-f]{40}) [0-9]+ ([0-9]+)`)

// blameLines returns, for each 1-based line of p at rev, the commit that last changed it: one git blame with an -L
// range per line.
func (r repo) blameLines(rev, p string, lines []int) (map[int]string, error) {
	args := []string{"blame", "--porcelain"}
	for _, l := range lines {
		args = append(args, "-L", fmt.Sprintf("%d,%d", l, l))
	}
	out, err := r.git(append(args, rev, "--", p)...)
	if err != nil {
		return nil, err
	}
	got := map[int]string{}
	for _, line := range strings.Split(out, "\n") {
		if m := reBlameHeader.FindStringSubmatch(line); m != nil {
			n, err := strconv.Atoi(m[blameFinalLine])
			if err != nil {
				return nil, err
			}
			got[n] = m[1]
		}
	}
	return got, nil
}

// blameFinalLine is the capture group of a blame header that holds the line's number in the final file.
const blameFinalLine = 2

// message returns a commit's full message.
func (r repo) message(sha string) (string, error) { return r.git("log", "-1", "--format=%B", sha) }

// isAncestor reports whether a is an ancestor of b (or b itself).
func (r repo) isAncestor(a, b string) (bool, error) {
	cmd := exec.Command("git", "-C", r.dir, "merge-base", "--is-ancestor", a, b)
	err := cmd.Run()
	if err == nil {
		return true, nil
	}
	var ee *exec.ExitError
	if asExit(err, &ee) && ee.ExitCode() == 1 { // git merge-base --is-ancestor: exit 1 is "not an ancestor"
		return false, nil
	}
	return false, fmt.Errorf("git merge-base --is-ancestor %s %s: %v", a, b, err)
}

// firstCommit returns the oldest commit in rev's history that added p, or "" when none did.
func (r repo) firstCommit(rev, p string) (string, error) {
	out, err := r.git("log", "--diff-filter=A", "--format=%H", rev, "--", p)
	if err != nil {
		return "", err
	}
	lines := strings.Fields(out)
	if len(lines) == 0 {
		return "", nil
	}
	return lines[len(lines)-1], nil
}

// asExit reports whether err is an *exec.ExitError and stores it in target.
func asExit(err error, target **exec.ExitError) bool {
	e, ok := err.(*exec.ExitError)
	if ok {
		*target = e
	}
	return ok
}

// source is one C or C++ file of the scope: its raw lines and, line for line, its code with every comment and the
// contents of every string and character literal blanked, so a pattern matches code only and a line keeps its number.
type source struct {
	path string
	raw  []string
	code []string
}

// lex splits text into lines and blanks comments and literal contents. A literal keeps its quotes, so `"x"` reads as
// `""`; a block comment that spans lines blanks each of them.
func lex(path string, text []byte) source {
	raw := strings.Split(strings.ReplaceAll(string(text), "\r\n", "\n"), "\n")
	code := make([]string, len(raw))
	inBlock := false
	for i, line := range raw {
		var b strings.Builder
		for j := 0; j < len(line); j++ {
			c := line[j]
			switch {
			case inBlock:
				if c == '*' && j+1 < len(line) && line[j+1] == '/' {
					inBlock = false
					j++
				}
			case c == '/' && j+1 < len(line) && line[j+1] == '/':
				j = len(line)
			case c == '/' && j+1 < len(line) && line[j+1] == '*':
				inBlock = true
				j++
			case c == '"' || c == '\'':
				b.WriteByte(c)
				for j++; j < len(line) && line[j] != c; j++ {
					if line[j] == '\\' {
						j++
					}
				}
				b.WriteByte(c)
			default:
				b.WriteByte(c)
			}
		}
		code[i] = b.String()
	}
	return source{path: path, raw: raw, code: code}
}

var spaceRun = regexp.MustCompile(`\s+`)

// normalized is a code line with its whitespace collapsed: the text a finding's id is made from, so an id survives a
// moved line, a reindent and a changed comment, and changes when the code of the site changes.
func normalized(code string) string { return strings.TrimSpace(spaceRun.ReplaceAllString(code, " ")) }
