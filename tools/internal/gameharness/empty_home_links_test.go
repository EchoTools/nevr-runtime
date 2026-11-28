package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// A Wine prefix links its known folders into the home. Some sit directly under drive_c/users/<user>/ (Desktop, Documents),
// and the default profile's Templates folder sits two levels deeper, at AppData/Roaming/Microsoft/Windows/Templates. The
// prefix step must replace every link that leaves the copy, at any depth under drive_c/users, with an empty directory, and it
// must leave links that stay in the copy and the home itself untouched.
func TestEmptyHomeLinksReplacesALinkThatLeavesTheCopyAtAnyDepth(t *testing.T) {
	t.Parallel()
	base := t.TempDir()
	copyRoot := filepath.Join(base, "copy")
	home := filepath.Join(base, "home")
	mustDirHL(t, filepath.Join(home, "Templates"))
	mustFileHL(t, filepath.Join(home, "Templates", "owner.txt"), "owner's file")

	users := filepath.Join(copyRoot, "echovr", prefixName, "drive_c", "users")
	nested := filepath.Join(users, "Default", "AppData", "Roaming", "Microsoft", "Windows")
	mustDirHL(t, nested)
	mustLinkHL(t, filepath.Join(home, "Templates"), filepath.Join(nested, "Templates"))

	mustDirHL(t, filepath.Join(users, "andrew"))
	mustLinkHL(t, home, filepath.Join(users, "andrew", "Desktop"))

	mustDirHL(t, filepath.Join(copyRoot, "kept"))
	mustLinkHL(t, filepath.Join(copyRoot, "kept"), filepath.Join(users, "andrew", "Documents"))

	replaced, err := emptyHomeLinks(copyRoot)
	if err != nil {
		t.Fatalf("emptyHomeLinks: %v", err)
	}
	if len(replaced) != 2 {
		t.Fatalf("replaced %d links, want 2 (the nested Templates and the top-level Desktop): %v", len(replaced), replaced)
	}
	assertEmptyDirHL(t, filepath.Join(nested, "Templates"))
	assertEmptyDirHL(t, filepath.Join(users, "andrew", "Desktop"))
	if info, err := os.Lstat(filepath.Join(users, "andrew", "Documents")); err != nil || info.Mode()&os.ModeSymlink == 0 {
		t.Fatalf("a link that stays in the copy was changed: %v", err)
	}
	if got, err := os.ReadFile(filepath.Join(home, "Templates", "owner.txt")); err != nil || string(got) != "owner's file" {
		t.Fatalf("the home's folder was written through a link: %v %q", err, got)
	}
}

func mustDirHL(t *testing.T, p string) {
	t.Helper()
	if err := os.MkdirAll(p, 0o755); err != nil {
		t.Fatal(err)
	}
}

func mustFileHL(t *testing.T, p, text string) {
	t.Helper()
	if err := os.WriteFile(p, []byte(text), 0o600); err != nil {
		t.Fatal(err)
	}
}

func mustLinkHL(t *testing.T, target, link string) {
	t.Helper()
	if err := os.Symlink(target, link); err != nil {
		t.Fatal(err)
	}
}

func assertEmptyDirHL(t *testing.T, p string) {
	t.Helper()
	info, err := os.Lstat(p)
	if err != nil {
		t.Fatalf("%s: %v", p, err)
	}
	if !info.IsDir() || info.Mode()&os.ModeSymlink != 0 {
		t.Fatalf("%s is not a plain directory after the replacement: mode %v", p, info.Mode())
	}
	entries, err := os.ReadDir(p)
	if err != nil {
		t.Fatal(err)
	}
	if len(entries) != 0 {
		t.Fatalf("%s is not empty after the replacement: %d entries", p, len(entries))
	}
}
