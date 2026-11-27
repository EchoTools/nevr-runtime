package gameharness

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// nevrRootOfCopy is the nEVR root inside the run's copy. The game's redirected _local and _temp (game_folder_redirect_rules.h)
// and the runtime's crash reports (CrashesDir) are written under it, so they are evidence the copy holds and the removal would
// delete.
func nevrRootOfCopy(f *fixture) string {
	return filepath.Join(f.cfg.CopyRoot(), "echovr/.wineprefix/drive_c/users/u/AppData/Local/nevr/echovr")
}

// The record step copies the crash reports and the redirected logs out of the copy before the end step removes it.
func TestTheRecordStepCopiesTheCrashReportsAndTheRedirectedLogsOut(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		root := nevrRootOfCopy(f)
		write(t, filepath.Join(root, "crashes", "report.txt"), "crash", testFileMode)
		write(t, filepath.Join(root, "game", "_temp", "crashes", "dump.dmp"), "dump", testFileMode)
		write(t, filepath.Join(root, "game", "_local", "r14logs", "r14.log"), "r14", testFileMode)
		return code, out
	}
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	out := filepath.Join(f.cfg.RunDir, evidenceName)
	for _, rel := range []string{"crashes/report.txt", "game_temp_crashes/dump.dmp", "game_local_r14logs/r14.log"} {
		if _, err := os.Stat(filepath.Join(out, rel)); err != nil {
			t.Errorf("%s was not copied out before the copy was removed: %v", rel, err)
		}
	}
}

// A record step that fails leaves the logs only in the copy, so the copy stays.
func TestARecordStepThatFailsKeepsTheCopy(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		code, out := inner(c)
		if err := os.RemoveAll(filepath.Join(nevrRootOfCopy(f), "logs")); err != nil {
			t.Fatal(err)
		}
		return code, out
	}
	res := f.execute()
	if res.FailedStep != "record" {
		t.Fatalf("%+v", res)
	}
	if copyGone(t, f) {
		t.Fatal("the copy went although the record step failed: its logs exist only there")
	}
	if res.Removed != nil || !strings.Contains(res.GameKept, "record") {
		t.Fatalf("the result does not say why the copy was kept: kept=%q removed=%+v", res.GameKept, res.Removed)
	}
}

// The result file names the removed copy and the reason a copy stayed, so an operator reads both from result.json.
func TestTheResultJSONNamesTheRemovedCopyAndTheKeptReason(t *testing.T) {
	removed, err := json.Marshal(Result{Removed: &Removal{Path: "/run/game", Bytes: 7}})
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(removed), `"removed_game":{"path":"/run/game","bytes":7}`) {
		t.Errorf("result.json does not name the removed copy: %s", removed)
	}
	kept, err := json.Marshal(Result{GameKept: "kept: -keep-game"})
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(kept), `"game_kept":"kept: -keep-game"`) {
		t.Errorf("result.json does not say why the copy stayed: %s", kept)
	}
}
