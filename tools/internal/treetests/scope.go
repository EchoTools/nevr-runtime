package treetests

// Scope reports whether discovery is the test map for file (nevr-pm's ruling on #2881): a Go file under tools/, a pytest file
// under tools/tests, and a root documentation file. Every other path stays with the committed map until its rules are ported.
func Scope(file string) bool {
	if isRootDocument(file) || goPackageFile(file) {
		return true
	}
	_, ok := pytestID(file)
	return ok
}

// RootDocument reports whether file is a root documentation file, which the documentation checks alone cover (docs.go).
func RootDocument(file string) bool {
	return isRootDocument(file)
}
