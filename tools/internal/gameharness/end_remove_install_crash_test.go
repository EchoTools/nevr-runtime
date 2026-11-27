package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// With the game-folder redirect not installed, the game writes its crash folders in the game folder itself: <install>\_temp\crashes,
// and bin\win10\_temp\crashes relative to its working directory (game_folder_redirect_rules.h; the launcher runs the game in
// bin\win10). Those are evidence too, and the record step copies them out before the copy is removed.
func TestTheRecordStepCopiesTheCrashDumpsTheGameWritesInItsOwnFolder(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		write(t, filepath.Join(f.cfg.CopyRoot(), "echovr/_temp/crashes/dump.dmp"), "dump", testFileMode)
		write(t, filepath.Join(f.cfg.CopyRoot(), "echovr/bin/win10/_temp/crashes/dump2.dmp"), "dump2", testFileMode)
		return code, out
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	out := filepath.Join(f.cfg.RunDir, evidenceName)
	for _, rel := range []string{"install_temp_crashes/dump.dmp", "bin_temp_crashes/dump2.dmp"} {
		if _, err := os.Stat(filepath.Join(out, rel)); err != nil {
			t.Errorf("%s was not copied out before the copy was removed: %v", rel, err)
		}
	}
}
