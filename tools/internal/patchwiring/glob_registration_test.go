package patchwiring

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/cmakeglob"
)

// registeredByGlob fails the test unless file is built into nevr_runtime by the glob of cmakePath's directory: the rule is
// cmakeglob.Problems, shared with the other wiring packages and the Python wiring tests.
func registeredByGlob(t *testing.T, cmakePath, file string) {
	t.Helper()
	for _, p := range cmakeglob.Problems(cmakeGlobRead(t), cmakePath, file) {
		t.Error(p)
	}
}

// cmakeGlobRead reads a repository file for cmakeglob: its text and whether it exists.
func cmakeGlobRead(t *testing.T) func(string) (string, bool) {
	return func(rel string) (string, bool) {
		b, err := os.ReadFile(filepath.Join(root(t), rel))
		if err != nil {
			return "", false
		}
		return string(b), true
	}
}
