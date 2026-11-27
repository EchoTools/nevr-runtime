package gameharness

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The game's refreshed token is moved into the per-run store by a rename. When that move cannot be made, the token is still in the
// copy, so the copy must stay: the end step removes the copy only when no game-written sign-in is left in it.
func TestTheCopyStaysWhileTheGameRefreshedSignInCannotBeMovedOut(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		replaceLinkAsTheGameDoes(t, f)
		// The per-run path becomes a directory with a file in it, so the rename of the game's file over it cannot be made.
		per := f.cfg.perRunSignIn()
		if err := os.Remove(per); err != nil {
			t.Fatal(err)
		}
		if err := os.MkdirAll(per, testDirMode); err != nil {
			t.Fatal(err)
		}
		write(t, filepath.Join(per, "blocker"), "x", testFileMode)
		return code, out
	}
	res := f.execute()
	if copyGone(t, f) {
		t.Fatalf("the copy went although the game's refreshed sign-in is still in it; %+v", res.Steps)
	}
	if want := filepath.Join(nevrRootOfCopy(f), signInFileName); res.SignInKept != want {
		t.Errorf("the sign-in kept is %q, want the refreshed file in the copy %q", res.SignInKept, want)
	}
	if !strings.Contains(res.GameKept, "refreshed sign-in") {
		t.Fatalf("the result does not say why the copy stayed: %q", res.GameKept)
	}
	if b, _ := os.ReadFile(filepath.Join(nevrRootOfCopy(f), signInFileName)); string(b) != "refreshed v3" {
		t.Fatalf("the game's refreshed sign-in is not in the kept copy: %q", b)
	}
}
