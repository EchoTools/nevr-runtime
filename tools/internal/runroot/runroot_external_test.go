// This test is in the external package runroot_test because it runs git through internal/testkit, and testkit imports
// this package (testkit.SafeDirectory names its scope from WorkRoot): an internal test that imported testkit would be an
// import cycle.
package runroot_test

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

// The default is the sibling nevr-runtime-work of the main checkout, from the main checkout and from a linked
// worktree of it: git-common-dir names the main checkout's .git in both, so every worktree of one clone agrees.
func TestWorkRootIsTheSiblingOfTheMainCheckoutFromMainAndFromAWorktree(t *testing.T) {
	env := testkit.Env(t)
	base, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	main := filepath.Join(base, "nevr-runtime")
	if err := os.Mkdir(main, 0o755); err != nil {
		t.Fatal(err)
	}
	testkit.Git(t, env, main, "init", "-q", "-b", "main")
	testkit.Git(t, env, main, "commit", "-q", "--allow-empty", "-m", "one")
	linked := filepath.Join(base, "linked")
	testkit.Git(t, env, main, "worktree", "add", "-q", "-b", "side", linked, "HEAD")
	want := filepath.Join(base, "nevr-runtime-work")
	for _, dir := range []string{main, linked} {
		t.Chdir(dir)
		got, err := runroot.WorkRoot(func(k string) string { return map[string]string{"HOME": "/h"}[k] })
		if err != nil || got != want {
			t.Errorf("from %s: got %q, %v; want %q", dir, got, err, want)
		}
	}
}
