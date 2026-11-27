package gameharness

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// noAccessMode is a file or directory this account can neither read nor enter.
const noAccessMode = 0o000

// enterOnlyMode is a directory this account can enter but not list.
const enterOnlyMode = 0o100

// lockOut makes p unreadable for the test and readable again when it ends, so the temporary directory can be removed.
func lockOut(t *testing.T, p string, restore os.FileMode) { lockOutAt(t, p, noAccessMode, restore) }

func lockOutAt(t *testing.T, p string, mode, restore os.FileMode) {
	t.Helper()
	if os.Geteuid() == 0 {
		t.Skip("root reads a path whatever its mode")
	}
	if err := os.Chmod(p, mode); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { os.Chmod(p, restore) })
}

func TestAnUnreadableLocalFolderIsLeftOutOfTheCopyAndRecorded(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests check the copy after the run; without it the copy is removed and the checks pass whatever the code does
	local := filepath.Join(f.install, installLocalDir)
	write(t, filepath.Join(local, "settings.cfg"), "owner only", testFileMode)
	lockOut(t, local, testDirMode)
	res := f.execute()
	if res.Verdict != VerdictGreen || len(res.Skipped) != 1 || res.Skipped[0] != local {
		t.Fatalf("verdict %q failed %q skipped %v", res.Verdict, res.FailedStep, res.Skipped)
	}
	if _, err := os.Lstat(filepath.Join(f.cfg.CopyRoot(), "echovr", installLocalDir)); !os.IsNotExist(err) {
		t.Errorf("the unreadable folder is in the copy: %v", err)
	}
	recorded := 0
	for _, e := range f.events {
		if e.Step == "copy" && e.Phase == PhaseSkip && strings.HasSuffix(e.Detail, local) {
			recorded++
		}
	}
	if recorded != 1 {
		t.Errorf("the skip has %d run-record events, want one: %+v", recorded, f.events)
	}
	doc, err := json.Marshal(res)
	if err != nil {
		t.Fatal(err)
	}
	var back map[string]any
	if err := json.Unmarshal(doc, &back); err != nil {
		t.Fatal(err)
	}
	if list, _ := back["skipped"].([]any); len(list) != 1 || list[0] != local {
		t.Errorf("result.json skipped: %v", back["skipped"])
	}
}

func TestALocalFolderThisAccountCanEnterButNotListIsLeftOut(t *testing.T) {
	f := newFixture(t)
	local := filepath.Join(f.install, installLocalDir)
	write(t, filepath.Join(local, "settings.cfg"), "owner only", testFileMode)
	lockOutAt(t, local, enterOnlyMode, testDirMode)
	if res := f.execute(); res.Verdict != VerdictGreen || len(res.Skipped) != 1 {
		t.Fatalf("failed %q skipped %v", res.FailedStep, res.Skipped)
	}
}

func TestAReadableLocalFolderIsCopied(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	write(t, filepath.Join(f.install, installLocalDir, "settings.cfg"), "readable", testFileMode)
	res := f.execute()
	if len(res.Skipped) != 0 {
		t.Fatalf("skipped %v", res.Skipped)
	}
	if b, err := os.ReadFile(filepath.Join(f.cfg.CopyRoot(), "echovr", installLocalDir, "settings.cfg")); err != nil || string(b) != "readable" {
		t.Errorf("the readable folder was not copied: %q %v", b, err)
	}
}

func TestAnyOtherUnreadablePathFailsTheCopyNamingIt(t *testing.T) {
	cases := map[string]func(f *fixture) string{
		"a file beside the game": func(f *fixture) string {
			p := filepath.Join(f.install, "bin/win10/pnsrad.dll")
			write(t, p, "dll", testFileMode)
			return p
		},
		"the game": func(f *fixture) string { return filepath.Join(f.install, "bin/win10/echovr.exe") },
		"a folder that is not the local one": func(f *fixture) string {
			p := filepath.Join(f.install, "bin/win10/_local2")
			write(t, filepath.Join(p, "x"), "x", testFileMode)
			return p
		},
	}
	for name, makeIt := range cases {
		t.Run(name, func(t *testing.T) {
			f := newFixture(t)
			p := makeIt(f)
			info, err := os.Stat(p)
			if err != nil {
				t.Fatal(err)
			}
			lockOut(t, p, info.Mode().Perm())
			res := f.execute()
			if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, p) || len(res.Skipped) != 0 {
				t.Fatalf("failed %q: %q skipped %v", res.FailedStep, res.Steps[copyStep].Error, res.Skipped)
			}
		})
	}
}

func TestASkipTheRunRecordCannotHoldEndsTheRunAtCopyBeforeAnythingIsCopied(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests check the copy after the run; without it the copy is removed and the checks pass whatever the code does
	local := filepath.Join(f.install, installLocalDir)
	write(t, filepath.Join(local, "settings.cfg"), "owner only", testFileMode)
	lockOut(t, local, testDirMode)
	f.cfg.Log = func(e Event) error {
		f.events = append(f.events, e)
		if e.Phase == PhaseSkip {
			return errors.New(recordFull)
		}
		return nil
	}
	res := f.execute()
	if res.FailedStep != "copy" || res.RecordError != recordFull || res.Steps[copyStep].Error != recordFull {
		t.Fatalf("failed %q record error %q copy %q", res.FailedStep, res.RecordError, res.Steps[copyStep].Error)
	}
	if _, err := os.Lstat(filepath.Join(f.cfg.CopyRoot(), "echovr")); !os.IsNotExist(err) {
		t.Errorf("the install was copied after its skip could not be recorded: %v", err)
	}
}

func TestALinkNamedLikeTheLocalFolderIsCopiedAsALinkNotLeftOut(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests read the copy the run made; its removal is tested in end_remove_test.go
	if err := os.Symlink("nowhere-in-the-install", filepath.Join(f.install, installLocalDir)); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if len(res.Skipped) != 0 {
		t.Fatalf("a link was left out by its name: %v", res.Skipped)
	}
	if target, err := os.Readlink(filepath.Join(f.cfg.CopyRoot(), "echovr", installLocalDir)); err != nil || target != "nowhere-in-the-install" {
		t.Fatalf("the link in the copy: %q %v (failed step %q)", target, err, res.FailedStep)
	}
}

func TestALocalFolderThatTurnsUnreadableAfterTheMeasureFailsTheCopyNamingIt(t *testing.T) {
	f := newFixture(t)
	f.cfg.KeepGame = true // these tests check the copy after the run; without it the copy is removed and the checks pass whatever the code does
	local := filepath.Join(f.install, installLocalDir)
	write(t, filepath.Join(local, "settings.cfg"), "readable when measured", testFileMode)
	free := f.cfg.FreeBytes
	f.cfg.FreeBytes = func(p string) (uint64, error) { // the copy step asks between its measure and its copy
		lockOut(t, local, testDirMode)
		return free(p)
	}
	res := f.execute()
	if res.FailedStep != "copy" || !strings.Contains(res.Steps[copyStep].Error, local) || len(res.Skipped) != 0 {
		t.Fatalf("failed %q: %q skipped %v", res.FailedStep, res.Steps[copyStep].Error, res.Skipped)
	}
	if _, err := os.Lstat(filepath.Join(f.cfg.CopyRoot(), "echovr", installLocalDir, "settings.cfg")); !os.IsNotExist(err) {
		t.Errorf("the folder's file is in the copy: %v", err)
	}
}
