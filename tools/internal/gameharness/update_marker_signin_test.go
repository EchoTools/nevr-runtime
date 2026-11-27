package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// The self-update writes its crash marker and its pending and state files under the nEVR root's update folder (src/core/update/names.h: kUpdateDir,
// kCrashedFile, kPendingJson, kStateJson). The record step copies them out before the copy is removed, like the crash reports.
func TestTheRecordStepCopiesTheSelfUpdateCrashMarkerAndPendingAndStateOut(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		update := filepath.Join(nevrRootOfCopy(f), "update")
		write(t, filepath.Join(update, "crashed"), "crashed", testFileMode)
		write(t, filepath.Join(update, "pending.json"), `{"v":1}`, testFileMode)
		write(t, filepath.Join(update, "state.json"), `{"s":1}`, testFileMode)
		return code, out
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	out := filepath.Join(f.cfg.RunDir, evidenceName, "update")
	for _, name := range []string{"crashed", "pending.json", "state.json"} {
		if _, err := os.Stat(filepath.Join(out, name)); err != nil {
			t.Errorf("update/%s was not copied out before the copy was removed: %v", name, err)
		}
	}
}

// The launcher links the per-run sign-in into the nEVR root. The game refreshes the token by writing a temp file and renaming it
// over .credentials.json (src/core/credential_write.h), which replaces the link with a regular file in the copy and leaves the
// per-run file with the old token. The write-back must take the refreshed token, not the old one.
func TestAGameRefreshThatReplacedTheSignInLinkIsWrittenBack(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		replaceLinkAsTheGameDoes(t, f)
		return code, out
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "refreshed v3" {
		t.Fatalf("the saved sign-in is %q; the game's refreshed token was lost", b)
	}
}

// The same refresh, when the launcher is killed before the run ends (the stop step fails): the write-back still takes the
// refreshed token, because the rename is atomic and the copy holds the complete file.
func TestAGameRefreshIsWrittenBackWhenTheLauncherWasKilled(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		replaceLinkAsTheGameDoes(t, f)
		_ = code
		return launcherFailed, out + "ABORT: killed\n"
	}
	res := f.execute()
	if res.FailedStep != stopStepName {
		t.Fatalf("%+v", res)
	}
	if b, _ := os.ReadFile(f.cfg.SavedSignIn); string(b) != "refreshed v3" {
		t.Fatalf("the saved sign-in is %q after a killed launcher; the game's refreshed token was lost", b)
	}
	if res.SignInKept != "" {
		t.Errorf("the sign-in was kept for a person though the write-back worked: %s", res.SignInKept)
	}
}

// replaceLinkAsTheGameDoes makes the launcher's link from the nEVR root's .credentials.json to the per-run sign-in, then has the
// game write its refreshed token to a temp file and rename it over the link.
func replaceLinkAsTheGameDoes(t *testing.T, f *fixture) {
	t.Helper()
	root := nevrRootOfCopy(f)
	if err := os.MkdirAll(root, testDirMode); err != nil {
		t.Fatal(err)
	}
	link := filepath.Join(root, ".credentials.json")
	if err := os.Symlink(f.cfg.perRunSignIn(), link); err != nil {
		t.Fatal(err)
	}
	write(t, link+".tmp", "refreshed v3", signInMode)
	if err := os.Rename(link+".tmp", link); err != nil {
		t.Fatal(err)
	}
}
