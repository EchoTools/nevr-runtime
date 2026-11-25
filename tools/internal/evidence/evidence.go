// Package evidence checks a commit message for what "What a landed commit carries" (AGENTS.md) lists. It reads the
// form only; whether a claim is true is the review's. Every commit names an issue (Closes, Fixes, Resolves, Refs, Part of
// or Completes #N) except one whose Conventional Commit type is docs (a one-shot documentation change has no issue, and
// its message is its record) and one that carries a "No-Issue: <reason>" trailer, the way to mark that this
// work has no issue. The trailer is a whole line starting at column 0, its key matched in any case, and its reason is
// not empty or white space only. A commit that names an issue still passes whatever else it carries.
//
// The Co-Authored-By trailers (AGENTS.md "Commit identity", "Credit the people whose work we integrate"): a person's
// credit is a trailer whose address is a GitHub noreply address; every other trailer names an agent, and exactly one
// agent trailer is required. A trailer that names a model (its name's first word is Claude, Opus, Sonnet, Haiku or
// Fable) or whose address is noreply@anthropic.com is refused, whatever else the message holds. A trailer whose address
// is the commit's author's (MissingAuthored, when an author is given) is refused: the author is the user, not a co-author.
package evidence

import (
	"regexp"
	"strconv"
	"strings"
)

const (
	typeFix  = "fix"
	typeDocs = "docs"
	// issueItemText is the item reported when a commit names no issue and carries no No-Issue trailer; it names the way out.
	issueItemText = "an issue reference (Closes #N or Refs #N), or a No-Issue: <reason> trailer when the work is marked as having none"
	// modelAddress is the address a model's Co-Authored-By trailer carries.
	modelAddress = "noreply@anthropic.com"
)

// modelWords are the first words of a trailer name that name a model; compared case-insensitively.
var modelWords = []string{"claude", "opus", "sonnet", "haiku", "fable"}

var (
	issueRef = regexp.MustCompile(`(?mi)\b(closes|fixes|resolves|refs|part of|completes) #\d+`)
	// subjectType is the Conventional Commits 1.0.0 prefix of a subject: type, optional scope, optional "!", colon.
	subjectType = regexp.MustCompile(`^([A-Za-z][A-Za-z0-9-]*)(\([^)]*\))?!?:`)
	exitWord    = regexp.MustCompile(`(?i)\bexit[ :=]*\d+|\brc[ :=]*\d+`)
	// trailerLineRe matches one Co-Authored-By trailer line, its key in any case (git reads trailer keys in any case), and
	// captures its value, "<name> <address>".
	trailerLineRe = regexp.MustCompile(`(?mi)^Co-Authored-By: (.+)$`)
	// personAddressRe is a person's GitHub noreply address, <id>+<login>@users.noreply.github.com.
	personAddressRe = regexp.MustCompile(`^[0-9]+\+[A-Za-z0-9-]+@users\.noreply\.github\.com$`)
	// noIssueRe is the "No-Issue: <reason>" trailer: at the start of a line, key in any case, a reason with at least one
	// non-white-space character on the same line.
	noIssueRe = regexp.MustCompile(`(?mi)^No-Issue:[ \t]*\S`)
)

// commitType returns the lower-cased Conventional Commit type of a subject line, or "" when the subject does not parse.
func commitType(subject string) string {
	m := subjectType.FindStringSubmatch(subject)
	if m == nil {
		return ""
	}
	return strings.ToLower(m[1])
}

// section returns the body of the "## name" section (heading matched by prefix) and whether it exists.
func section(msg, prefix string) (string, bool) {
	lines := strings.Split(msg, "\n")
	for i, l := range lines {
		if !strings.HasPrefix(l, "## "+prefix) {
			continue
		}
		var body []string
		for _, n := range lines[i+1:] {
			if strings.HasPrefix(n, "## ") {
				break
			}
			body = append(body, n)
		}
		return strings.TrimSpace(strings.Join(body, "\n")), true
	}
	return "", false
}

// splitTrailer returns the name and the address of a Co-Authored-By value; the address is "" when the value has none.
func splitTrailer(value string) (name, address string) {
	v := strings.TrimSpace(value)
	i := strings.LastIndex(v, "<")
	if i < 0 || !strings.HasSuffix(v, ">") {
		return v, ""
	}
	return strings.TrimSpace(v[:i]), strings.TrimSpace(v[i+1 : len(v)-1])
}

// namesAModel reports whether a trailer names a model: its address is the model address, or the first word of its name
// is a model word.
func namesAModel(name, address string) bool {
	if strings.EqualFold(address, modelAddress) {
		return true
	}
	words := strings.Fields(name)
	if len(words) == 0 {
		return false
	}
	first := strings.ToLower(words[0])
	for _, w := range modelWords {
		if first == w {
			return true
		}
	}
	return false
}

// trailerItems checks the Co-Authored-By trailers: a model's is refused, and the author's own address is refused (the
// author is the user, not a co-author); exactly one agent's is required. A person's credit is neither, and an agent
// trailer is one that is none of these. authorEmail is "" when no author is known, and then the author rule is not checked.
func trailerItems(msg, authorEmail string) []string {
	var items, agents []string
	for _, t := range trailerLineRe.FindAllStringSubmatch(msg, -1) {
		line := t[0]
		name, address := splitTrailer(t[1])
		switch {
		case namesAModel(name, address):
			items = append(items, "a Co-Authored-By trailer names a model, not the agent that did the work (AGENTS.md \"Commit identity\"): \""+line+"\"")
		case authorEmail != "" && strings.EqualFold(address, authorEmail):
			items = append(items, "the author is not a co-author: the author is the user, and the one trailer names the agent or skill (AGENTS.md \"Commit identity\"): \""+line+"\"")
		case personAddressRe.MatchString(address):
			// a person's credit: not an agent, and not refused
		default:
			agents = append(agents, line)
		}
	}
	switch {
	case len(agents) == 0:
		items = append(items, "a Co-Authored-By trailer")
	case len(agents) > 1:
		quoted := make([]string, len(agents))
		for i, a := range agents {
			quoted[i] = "\"" + a + "\""
		}
		items = append(items, "one agent Co-Authored-By trailer, not "+strconv.Itoa(len(agents))+" (AGENTS.md \"Commit identity\" names one agent): "+strings.Join(quoted, ", "))
	}
	return items
}

// Missing returns what the message lacks, with no author known: the author rule is not checked.
func Missing(msg string) []string { return MissingAuthored(msg, "") }

// MissingAuthored is Missing with the commit's author address: a trailer that names that address is refused. An empty
// authorEmail (the -file mode, which reads no commit) leaves that rule unchecked.
func MissingAuthored(msg, authorEmail string) []string { return checkMessage(msg, authorEmail) }

// SplitAuthor splits the output of git log --format=%ae%n%B into the author's address (its first line) and the message
// (the rest).
func SplitAuthor(out string) (email, msg string) {
	email, msg, _ = strings.Cut(out, "\n")
	return email, msg
}

// checkMessage is the message check (the body of Missing).
func checkMessage(msg, authorEmail string) []string {
	var missing []string
	need := func(prefix string) string {
		body, ok := section(msg, prefix)
		if !ok {
			missing = append(missing, "section \"## "+prefix+"\"")
		} else if body == "" {
			missing = append(missing, "section \"## "+prefix+"\" is empty")
		}
		return body
	}
	need("Search statement")
	need("Symbols")
	need("Mutants")
	need("Platform parity")
	ev, ok := section(msg, "Commands and results")
	if !ok {
		ev, ok = section(msg, "Evidence")
	}
	switch {
	case !ok:
		missing = append(missing, "section \"## Commands and results\" (or \"## Evidence\")")
	case !exitWord.MatchString(ev):
		missing = append(missing, "an exit code in the commands section (\"exit 0\")")
	}
	subject, _, _ := strings.Cut(msg, "\n")
	kind := commitType(subject)
	if kind == typeFix {
		need("Siblings")
	}
	if kind != typeDocs && !issueRef.MatchString(msg) && !noIssueRe.MatchString(msg) {
		missing = append(missing, issueItemText)
	}
	missing = append(missing, trailerItems(msg, authorEmail)...)
	return missing
}
