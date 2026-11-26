package treetests

import (
	"path"
	"strings"
)

// The documentation checks: a change to a root documentation file selects these, besides the tests that name it and the
// scanners and walks that read it (#2881). The ids are doc-paths (every Markdown and C-family file's links), go:cmd/one-home
// (every tracked Markdown file), and agents-imports (AGENTS.md alone, its imports).
const (
	docPathsID    = "doc-paths"
	oneHomeID     = "go:cmd/one-home"
	agentsImports = "agents-imports"
	agentsFile    = "AGENTS.md"
	docsTree      = "docs/"
	skillFile     = "SKILL.md"
	skillsTree    = ".claude/skills/"
)

// isRootDocument reports whether file is a documentation file the discovery gives the documentation checks: AGENTS.md,
// a Markdown file under docs/, or a skill's SKILL.md.
func isRootDocument(file string) bool {
	switch {
	case file == agentsFile:
		return true
	case strings.HasPrefix(file, docsTree) && strings.HasSuffix(file, ".md"):
		return true
	case strings.HasPrefix(file, skillsTree) && path.Base(file) == skillFile:
		return true
	}
	return false
}

// applyDocumentRule gives each root documentation file the documentation checks, besides the tests that name it (the references
// rules): a test that names a document reads it, so a change to it runs that test.
func applyDocumentRule(tracked []string, cov Coverage) {
	for _, file := range tracked {
		if !isRootDocument(file) {
			continue
		}
		ids := []string{docPathsID, oneHomeID}
		if file == agentsFile {
			ids = append(ids, agentsImports)
		}
		for _, id := range ids {
			cov.add(file, id)
		}
	}
}
