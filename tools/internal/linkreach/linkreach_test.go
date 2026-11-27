package linkreach

import (
	"fmt"
	"os"
	"path/filepath"
	"testing"
)

// Modes of what a test makes.
const (
	dirMode  = 0o755
	fileMode = 0o644
)

// extraLinks is how many links a chain has beyond the limit.
const extraLinks = 3

// tree makes a directory with a real file, a real directory, and returns its resolved path (the temp directory may itself be a link).
func tree(t *testing.T) string {
	t.Helper()
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(root, "dir"), dirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(root, "dir", "file"), []byte("x"), fileMode); err != nil {
		t.Fatal(err)
	}
	return root
}

func link(t *testing.T, text, at string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(at), dirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(text, at); err != nil {
		t.Fatal(err)
	}
}

func TestAnExistingLinkResolvesAsEvalSymlinksDoes(t *testing.T) {
	root := tree(t)
	link(t, filepath.Join(root, "dir", "file"), filepath.Join(root, "l"))
	link(t, "dir", filepath.Join(root, "d"))
	for p, want := range map[string]string{
		filepath.Join(root, "l"):         filepath.Join(root, "dir", "file"),
		filepath.Join(root, "d", "file"): filepath.Join(root, "dir", "file"),
		filepath.Join(root, "dir"):       filepath.Join(root, "dir"),
	} {
		if got, err := Reach(p); err != nil || got != want {
			t.Errorf("Reach(%s) = %q, %v; want %q", p, got, err, want)
		}
	}
}

func TestADanglingLinkLeadsWhereItsTextSays(t *testing.T) {
	root := tree(t)
	link(t, filepath.Join(root, "dir", "missing"), filepath.Join(root, "abs"))
	link(t, "../dir/missing", filepath.Join(root, "sub", "rel"))
	link(t, "dir", filepath.Join(root, "d"))
	link(t, "d/missing", filepath.Join(root, "viadirlink"))
	want := filepath.Join(root, "dir", "missing")
	for _, p := range []string{filepath.Join(root, "abs"), filepath.Join(root, "sub", "rel"), filepath.Join(root, "viadirlink")} {
		if got, err := Reach(p); err != nil || got != want {
			t.Errorf("Reach(%s) = %q, %v; want %q", p, got, err, want)
		}
	}
}

func TestAChainOfDanglingLinksIsFollowedToItsEnd(t *testing.T) {
	root := tree(t)
	link(t, filepath.Join(root, "b"), filepath.Join(root, "a"))
	link(t, filepath.Join(root, "dir", "nowhere"), filepath.Join(root, "b"))
	if got, err := Reach(filepath.Join(root, "a")); err != nil || got != filepath.Join(root, "dir", "nowhere") {
		t.Errorf("%q, %v", got, err)
	}
}

func TestAMissingPathBelowADanglingLinkJoinsTheRest(t *testing.T) {
	root := tree(t)
	link(t, filepath.Join(root, "dir", "newdir"), filepath.Join(root, "l"))
	if got, err := Reach(filepath.Join(root, "l", "x", "y")); err != nil || got != filepath.Join(root, "dir", "newdir", "x", "y") {
		t.Errorf("%q, %v", got, err)
	}
}

func TestAPathThatIsNotALinkAndDoesNotExistIsWhereItWouldBe(t *testing.T) {
	root := tree(t)
	link(t, "dir", filepath.Join(root, "d"))
	if got, err := Reach(filepath.Join(root, "d", "new")); err != nil || got != filepath.Join(root, "dir", "new") {
		t.Errorf("%q, %v", got, err)
	}
}

func TestALoopOfLinksIsAnError(t *testing.T) {
	root := tree(t)
	link(t, filepath.Join(root, "b"), filepath.Join(root, "a"))
	link(t, filepath.Join(root, "a"), filepath.Join(root, "b"))
	if got, err := Reach(filepath.Join(root, "a")); err == nil {
		t.Errorf("a loop reached %q", got)
	}
}

// kernelLinkLimit is MAXSYMLINKS of Linux, the number of links a path may pass through.
const kernelLinkLimit = 40

func chain(t *testing.T, root string, n int) string {
	t.Helper()
	for i := 0; i < n; i++ {
		link(t, filepath.Join(root, fmt.Sprintf("l%d", i+1)), filepath.Join(root, fmt.Sprintf("l%d", i)))
	}
	return filepath.Join(root, "l0")
}

func TestAPathThroughExactlyTheKernelsLimitOfLinksResolvesAndOneMoreDoesNot(t *testing.T) {
	root := tree(t)
	if got, err := Reach(chain(t, root, kernelLinkLimit)); err != nil || got != filepath.Join(root, fmt.Sprintf("l%d", kernelLinkLimit)) {
		t.Errorf("a chain of %d links: %q, %v", kernelLinkLimit, got, err)
	}
	if got, err := Reach(chain(t, tree(t), kernelLinkLimit+1)); err == nil {
		t.Errorf("a chain of %d links reached %q", kernelLinkLimit+1, got)
	}
	if got, err := Reach(chain(t, tree(t), kernelLinkLimit+extraLinks)); err == nil {
		t.Errorf("a chain of %d links reached %q", kernelLinkLimit+extraLinks, got)
	}
}

// A ".." after a link to a directory is the parent of the directory the link leads to, not of the link (the reviewer's cases of #2918).
func TestADotDotAfterALinkGoesUpFromWhereTheLinkLeads(t *testing.T) {
	root := tree(t)
	install := filepath.Join(root, "install", "echovr", "_local")
	if err := os.MkdirAll(filepath.Join(install, "sub"), dirMode); err != nil {
		t.Fatal(err)
	}
	// Case A: a link to the file system root, as a Wine prefix's z: is, and a text that goes up from it and down into the install.
	link(t, "/", filepath.Join(root, "copy", "dosdevices", "z:"))
	rel, err := filepath.Rel("/", install)
	if err != nil {
		t.Fatal(err)
	}
	link(t, "z:/../"+rel+"/a.log", filepath.Join(root, "copy", "dosdevices", "LA"))
	if got, err := Reach(filepath.Join(root, "copy", "dosdevices", "LA")); err != nil || got != filepath.Join(install, "a.log") {
		t.Errorf("case A: %q, %v; want %q", got, err, filepath.Join(install, "a.log"))
	}
	// Case B: an absolute text that goes through a link to a directory in the install and then up.
	link(t, filepath.Join(install, "sub"), filepath.Join(root, "outside", "esc"))
	link(t, filepath.Join(root, "outside", "esc")+"/../b.log", filepath.Join(root, "copy", "LB"))
	if got, err := Reach(filepath.Join(root, "copy", "LB")); err != nil || got != filepath.Join(install, "b.log") {
		t.Errorf("case B: %q, %v; want %q", got, err, filepath.Join(install, "b.log"))
	}
	// A path with "." and a trailing slash.
	if got, err := Reach(filepath.Join(root, "dir") + "/./"); err != nil || got != filepath.Join(root, "dir") {
		t.Errorf("dot and slash: %q, %v", got, err)
	}
}
