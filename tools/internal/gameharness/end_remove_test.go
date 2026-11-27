package gameharness

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The run's copy of the game (CopyRoot) is removed when the run ends, whatever its verdict: a copy is about 5 GiB, and a run
// left behind fills the disk. The evidence beside the copy stays. -keep-game (Config.KeepGame) keeps the copy, and so does a
// copy whose stop step failed, because a game may still run in it.

// copyGone reports whether the run's copy of the game is no longer on disk.
func copyGone(t *testing.T, f *fixture) bool {
	t.Helper()
	_, err := os.Lstat(f.cfg.CopyRoot())
	return os.IsNotExist(err)
}

// recordNamesRemoval reports whether one end record names the removed copy and the bytes it held.
func recordNamesRemoval(f *fixture, copyRoot string) bool {
	for _, e := range f.events {
		if e.Step == "end" && strings.Contains(e.Detail, copyRoot) && strings.Contains(e.Detail, "bytes") {
			return true
		}
	}
	return false
}

func TestTheEndStepRemovesTheRunsCopyOfTheGameAndKeepsTheEvidence(t *testing.T) {
	f := newFixture(t)
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if !copyGone(t, f) {
		t.Fatal("the run's copy of the game is still on disk after a green run")
	}
	if res.Removed == nil || res.Removed.Path != f.cfg.CopyRoot() || res.Removed.Bytes <= 0 {
		t.Fatalf("the result does not say what was removed: %+v", res.Removed)
	}
	if _, err := os.Stat(filepath.Join(f.cfg.RunDir, evidenceName, "nevr-1.jsonl")); err != nil {
		t.Errorf("the log copied out of the copy went: %v", err)
	}
	if !recordNamesRemoval(f, f.cfg.CopyRoot()) {
		t.Errorf("no end record names the removed copy and its bytes: %+v", f.events)
	}
}

func TestTheCopyIsRemovedWhenTheRunIsRedToo(t *testing.T) {
	f := newFixture(t)
	f.runner.runCopy = func(Cmd) (int, string) { return runCopyFailed, "a sign-in file is in the copy\n" }
	res := f.execute()
	if res.Verdict != VerdictRed {
		t.Fatalf("%+v", res)
	}
	if !copyGone(t, f) {
		t.Fatal("a red run left its copy of the game behind")
	}
}

func TestKeepGameKeepsTheCopyAndTheResultSaysWhy(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true
	res := f.execute()
	if res.Verdict != VerdictGreen {
		t.Fatalf("%+v", res)
	}
	if copyGone(t, f) {
		t.Fatal("-keep-game removed the run's copy of the game")
	}
	if res.Removed != nil || !strings.Contains(res.GameKept, "keep-game") {
		t.Fatalf("the result does not say the copy was kept: removed=%+v kept=%q", res.Removed, res.GameKept)
	}
}

func TestACopyWhoseStopStepFailedIsKeptBecauseAGameMayStillRun(t *testing.T) {
	f := newFixture(t)
	inner := f.runner.scope
	f.runner.scope = func(c Cmd) (int, string) {
		inner(c)
		return launcherFailed, "ABORT: a run holds the lock\n"
	}
	res := f.execute()
	if res.FailedStep != stopStepName {
		t.Fatalf("%+v", res)
	}
	if copyGone(t, f) {
		t.Fatal("the copy went while its stop step had failed, so a game may still run in it")
	}
	if res.Removed != nil || !strings.Contains(res.GameKept, "stop") {
		t.Fatalf("the result does not say why the copy was kept: kept=%q removed=%+v", res.GameKept, res.Removed)
	}
}
