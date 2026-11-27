package treetests

// Scope reports whether discovery is the test map for file (#2881): a Go file under tools/, a pytest file under tools/tests, a
// root documentation file, a file a fixed rule names (FixedRules), and a file of a kind that has no test of its own that
// no build tree can give tests (reasons.go). Every other path stays with the committed map until its rules are ported.
func Scope(file string) bool {
	if isRootDocument(file) || goPackageFile(file) || fixedRuleMatches(file) || reasonInScope(file) {
		return true
	}
	_, ok := pytestID(file)
	return ok
}

// RootDocument reports whether file is a root documentation file, which the documentation checks alone cover (docs.go).
func RootDocument(file string) bool {
	return isRootDocument(file)
}
