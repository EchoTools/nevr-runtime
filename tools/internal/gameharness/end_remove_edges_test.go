package gameharness

import (
	"os"
	"path/filepath"
	"testing"
)

// treeBytes counts the regular files under a directory and never follows a link: the 10-byte file a link points at is not in
// the count, and the 3- and 5-byte files are.
func TestTreeBytesCountsRegularFilesAndNeverFollowsALink(t *testing.T) {
	dir := t.TempDir()
	outside := filepath.Join(t.TempDir(), "outside.bin")
	write(t, outside, "0123456789", testFileMode)
	write(t, filepath.Join(dir, "a.txt"), "abc", testFileMode)
	write(t, filepath.Join(dir, "sub", "b.txt"), "defgh", testFileMode)
	if err := os.Symlink(outside, filepath.Join(dir, "link")); err != nil {
		t.Fatal(err)
	}
	got, err := treeBytes(dir)
	if err != nil || got != 8 {
		t.Fatalf("treeBytes = %d, %v; want 8 (the regular files only)", got, err)
	}
}

// A run that ends before it made its copy has nothing to remove, and its end step stays green.
func TestAFailedSourceLeavesNoCopyAndTheEndStepStaysGreen(t *testing.T) {
	f := newFixture(t)
	if err := os.RemoveAll(f.install); err != nil {
		t.Fatal(err)
	}
	res := f.execute()
	if res.FailedStep != "source" {
		t.Fatalf("%+v", res)
	}
	for _, s := range res.Steps {
		if s.Name == "end" && (s.Skipped || s.Error != "") {
			t.Errorf("end: %+v", s)
		}
	}
	if res.Removed != nil {
		t.Errorf("a copy was reported removed though none was made: %+v", res.Removed)
	}
}
