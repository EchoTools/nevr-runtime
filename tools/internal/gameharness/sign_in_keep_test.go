package gameharness

import (
	"os"
	"testing"
)

// When the write-back of a game's refreshed sign-in fails, the copy is removed at the end, so the per-run store must already
// hold the refreshed token: it is the one file the run keeps for a person (SignInKept names it).
func TestAFailedWriteBackKeepsTheGameRefreshedTokenInTheRunsStore(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		replaceLinkAsTheGameDoes(t, f)
		// A file that stands where the write-back's temp file goes makes the write-back fail (writeExclusive).
		write(t, f.cfg.SavedSignIn+".new", "someone else's file", testFileMode)
		return code, out
	}
	res := f.execute()
	if res.SignInKept != f.cfg.perRunSignIn() {
		t.Fatalf("the sign-in kept for a person is %q, want the per-run store; %+v", res.SignInKept, res.Steps)
	}
	if b, _ := os.ReadFile(f.cfg.perRunSignIn()); string(b) != "refreshed v3" {
		t.Fatalf("the per-run store holds %q after a failed write-back; the game's refreshed token is lost with the copy", b)
	}
}
