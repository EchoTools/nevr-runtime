// Command comment-cites-commit fails when a comment in src/ or sdk/ cites a commit message for a fact.
//
//	comment-cites-commit [-root dir]
//
// AGENTS.md ("Documentation, plans and findings": docs state the current tree) forbids a comment that sends the reader to
// a commit message. A comment states its fact, or says the tree does not show it; the commit is not where a reader of the
// code looks. This command reads the comments of every C-family source file under src/ and sdk/ (the files `git ls-files`
// lists when -root is a git work tree, otherwise a walk) and prints each comment line that cites a commit message as
// "<file>:<line>: <text>".
//
// A comment cites a commit message when it says "see/per/in/from/by/recorded in/stated in the commit message" (or
// "msg", "body"), or says that "the commit message records/says/states/names/lists/explains/shows" something.
//
// What it allows: the credit AGENTS.md requires ("Ported from <login>'s <file or function> (<commit or URL>)" names a
// commit as a source, never a commit message, and does not match), and a comment line that credits a person ("credited in
// the commit body", AGENTS.md "Credit the people whose work we integrate": someone with no GitHub account is credited in
// the commit body). The credit exemption is a word match on "credit"; it cannot tell a real credit from a comment that
// merely uses the word.
//
// What it cannot see: a citation worded another way ("the message of 7beccee"), a comment in a file of another kind
// (CMake, shell, Python, Lua), and a citation inside a string. It checks the wording of a comment, not whether the fact
// is true.
//
// Exit codes: 0 no comment cites a commit message; 1 a comment does; 2 a flag is wrong, a file cannot be read, or the
// tree has no source file to read (a guard that read nothing guards nothing).
package main

import (
	"bytes"
	"flag"
	"fmt"
	"io"
	"io/fs"
	"log/slog"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strings"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

// clipWidth is how many bytes of a comment are printed.
const clipWidth = 120

// exitUsage is the exit code of a bad flag, an unreadable file, or a tree with no source to read.
const exitUsage = 2

// scopeDirs are the directories whose comments are read.
var scopeDirs = []string{"src/", "sdk/"}

// sourceExts are the file extensions whose comments use // and /* */.
var sourceExts = map[string]bool{
	".h": true, ".hpp": true, ".hh": true, ".inl": true, ".inc": true,
	".c": true, ".cc": true, ".cpp": true, ".cxx": true,
	".java": true, ".kt": true, ".rs": true, ".go": true, ".proto": true,
}

// citation matches the two shapes of a comment that sends the reader to a commit message: a preposition and the message
// ("see the commit message"), and the message as the subject of a verb ("the commit message records ...").
var citation = regexp.MustCompile(`(?i)\b(?:(?:see|per|in|from|by)\s+(?:the|this|that|its|their|a)\s+commit\s+(?:message|msg|body)|(?:the|this|that|its|their)\s+commit\s+(?:message|msg|body)\s+(?:records?|says?|states?|names?|lists?|explains?|shows?|has|have|carries|holds|gives?|describes?))\b`)

// credit matches a comment that credits a person; AGENTS.md has such a credit go in the commit body.
var credit = regexp.MustCompile(`(?i)\bcredit(?:s|ed|ing)?\b`)

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

// run is execute with the tool's run log: one "invoked" and one "finished" record in
// $XDG_STATE_HOME/nevr-runtime/comment-cites-commit.jsonl (internal/runlog). A log that cannot be written is exit 74,
// never a run without its record.
func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation("comment-cites-commit", args, getenv, stderr, func(*slog.Logger) int { return execute(args, stdout, stderr) })
}

func execute(args []string, stdout, stderr io.Writer) int {
	fl := flag.NewFlagSet("comment-cites-commit", flag.ContinueOnError)
	fl.SetOutput(stderr)
	root := fl.String("root", ".", "repository root")
	if err := fl.Parse(args); err != nil {
		return exitUsage
	}
	files, err := sourceFiles(*root)
	if err != nil {
		fmt.Fprintf(stderr, "comment-cites-commit: %v\n", err)
		return exitUsage
	}
	if len(files) == 0 {
		fmt.Fprintf(stderr, "comment-cites-commit: no source file under %s in %s\n", strings.Join(scopeDirs, " or "), *root)
		return exitUsage
	}
	var found []string
	for _, f := range files {
		b, err := os.ReadFile(filepath.Join(*root, f))
		if err != nil {
			fmt.Fprintf(stderr, "comment-cites-commit: %v\n", err)
			return exitUsage
		}
		for _, h := range Citations(string(b)) {
			found = append(found, fmt.Sprintf("%s:%d: %s", f, h.Line, clip(h.Text)))
		}
	}
	sort.Strings(found)
	for _, s := range found {
		fmt.Fprintln(stdout, s)
	}
	if len(found) > 0 {
		fmt.Fprintf(stderr, "comment-cites-commit: %d comment line(s) cite a commit message; state the fact in the comment, or say the tree does not show it\n", len(found))
		return 1
	}
	return 0
}

// Hit is one comment line that cites a commit message.
type Hit struct {
	Line int
	Text string
}

// Citations returns the comment lines of one C-family source text that cite a commit message.
func Citations(src string) []Hit {
	var hits []Hit
	inBlock := false
	for i, line := range strings.Split(src, "\n") {
		var comment string
		comment, inBlock = commentText(line, inBlock)
		if comment == "" || !citation.MatchString(comment) || credit.MatchString(comment) {
			continue
		}
		hits = append(hits, Hit{Line: i + 1, Text: comment})
	}
	return hits
}

// commentText returns the comment part of one line and whether a block comment is still open at its end.
func commentText(line string, inBlock bool) (string, bool) {
	var parts []string
	rest := line
	for {
		if inBlock {
			end := strings.Index(rest, "*/")
			if end < 0 {
				parts = append(parts, rest)
				return strings.Join(parts, " "), true
			}
			parts = append(parts, rest[:end])
			rest = rest[end+len("*/"):]
			inBlock = false
			continue
		}
		slash := strings.Index(rest, "//")
		block := strings.Index(rest, "/*")
		switch {
		case slash >= 0 && (block < 0 || slash < block):
			parts = append(parts, rest[slash+len("//"):])
			return strings.Join(parts, " "), false
		case block >= 0:
			rest = rest[block+len("/*"):]
			inBlock = true
		default:
			return strings.Join(parts, " "), false
		}
	}
}

func clip(s string) string {
	s = strings.TrimSpace(s)
	if len(s) > clipWidth {
		return s[:clipWidth] + "..."
	}
	return s
}

// sourceFiles lists the C-family source files under the scope directories, slash-separated and relative to root.
func sourceFiles(root string) ([]string, error) {
	var all []string
	if _, err := os.Stat(filepath.Join(root, ".git")); err == nil {
		cmd := exec.Command("git", "-C", root, "ls-files", "-z", "--", "src", "sdk")
		var out bytes.Buffer
		cmd.Stdout = &out
		if err := cmd.Run(); err != nil {
			return nil, fmt.Errorf("git ls-files: %w", err)
		}
		for _, p := range strings.Split(out.String(), "\x00") {
			if p != "" {
				all = append(all, p)
			}
		}
	} else {
		for _, d := range scopeDirs {
			base := filepath.Join(root, filepath.FromSlash(strings.TrimSuffix(d, "/")))
			err := filepath.WalkDir(base, func(p string, e fs.DirEntry, err error) error {
				if err != nil {
					if os.IsNotExist(err) {
						return nil
					}
					return err
				}
				if !e.IsDir() {
					rel, _ := filepath.Rel(root, p)
					all = append(all, filepath.ToSlash(rel))
				}
				return nil
			})
			if err != nil {
				return nil, err
			}
		}
	}
	var out []string
	for _, p := range all {
		if !sourceExts[strings.ToLower(filepath.Ext(p))] {
			continue
		}
		// A tracked file that is gone from the work tree (a deletion not yet committed) is not read.
		if _, err := os.Stat(filepath.Join(root, p)); err != nil {
			continue
		}
		out = append(out, p)
	}
	sort.Strings(out)
	return out, nil
}
