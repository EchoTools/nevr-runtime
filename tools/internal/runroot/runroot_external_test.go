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

// The default does not depend on the checkout: from the main checkout, from a linked worktree of it and from a directory
// in no checkout it is the same $XDG_CACHE_HOME/nevr-runtime-work, so a clone anywhere names one per-user root.
func TestWorkRootIsTheSameCacheRootFromMainAWorktreeAndOutside(t *testing.T) {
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
	outside := filepath.Join(base, "outside")
	if err := os.Mkdir(outside, 0o755); err != nil {
		t.Fatal(err)
	}
	cache := filepath.Join(base, "cache")
	want := filepath.Join(cache, "nevr-runtime-work")
	for _, dir := range []string{main, linked, outside} {
		t.Chdir(dir)
		got, err := runroot.WorkRoot(func(k string) string { return map[string]string{"HOME": "/h", "XDG_CACHE_HOME": cache}[k] })
		if err != nil || got != want {
			t.Errorf("from %s: got %q, %v; want %q", dir, got, err, want)
		}
	}
}
