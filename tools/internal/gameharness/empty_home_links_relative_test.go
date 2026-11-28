package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// A relative link resolves against the folder it sits in, not against the profile, and the step's walk reaches every depth. A
// link two folders below the profile must be judged from its own folder: a target that resolves inside the copy stays, and one
// that resolves outside the copy is replaced. Resolving it from the profile instead would judge the inside link as outside.
func TestEmptyHomeLinksResolvesARelativeLinkFromItsOwnFolder(t *testing.T) {
	t.Parallel()
	base := t.TempDir()
	copyRoot := filepath.Join(base, "copy")
	mustDirHL(t, filepath.Join(copyRoot, "kept"))
	profile := filepath.Join(copyRoot, "echovr", prefixName, "drive_c", "users", "u")
	nested := filepath.Join(profile, "Documents", "sub")
	mustDirHL(t, nested)

	// From nested, seven ".." reach the copy root, so "kept" is inside the copy. Eight reach base, outside the copy.
	inside := filepath.Join(nested, "inside")
	outside := filepath.Join(nested, "outside")
	mustLinkHL(t, "../../../../../../../kept", inside)
	mustLinkHL(t, "../../../../../../../../home", outside)

	replaced, err := emptyHomeLinks(copyRoot)
	if err != nil {
		t.Fatalf("emptyHomeLinks: %v", err)
	}
	if len(replaced) != 1 || replaced[0] != outside {
		t.Fatalf("replaced %v, want only the link that leaves the copy: %s", replaced, outside)
	}
	if info, err := os.Lstat(inside); err != nil || info.Mode()&os.ModeSymlink == 0 {
		t.Fatalf("a relative link that resolves inside the copy was changed: %v", err)
	}
	assertEmptyDirHL(t, outside)
}
