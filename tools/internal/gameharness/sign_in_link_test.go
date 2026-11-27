package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// A launcher that was killed before its trap ran, with the game having refreshed nothing, leaves the launcher's link in the copy.
// The write-back must leave that link alone: the per-run store is the file it points at, and a link is never taken as the game's
// refreshed sign-in (gameWrittenSignIn takes a regular file only).
func TestAKilledLauncherWithTheLinkStillInTheCopyLeavesTheRunsStoreAlone(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		_, out := inner(c) // the game's sign-in store is per-run: "saved sign-in v2" after the run
		root := nevrRootOfCopy(f)
		if err := os.MkdirAll(root, testDirMode); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink(f.cfg.perRunSignIn(), filepath.Join(root, signInFileName)); err != nil {
			t.Fatal(err)
		}
		return launcherFailed, out + "ABORT: killed\n" // the stop step fails; the sign-in out still runs
	}
	res := f.execute()
	if res.FailedStep != stopStepName {
		t.Fatalf("%+v", res)
	}
	if res.SignInKept != "" {
		t.Errorf("the sign-in was kept for a person though nothing was refreshed: %s", res.SignInKept)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "saved sign-in v2" {
		t.Errorf("the saved sign-in is %q, want the run's own store", b)
	}
	if copyGone(t, f) {
		t.Errorf("the copy went although the launcher was killed (the stop step failed, and a game may still run in it)")
	}
}
