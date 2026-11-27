package gameharness

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The -config flag (#2875, the veil-off stock run): the given yaml is staged in the run's own config directory, with the sha256 of
// its bytes recorded and its contents never.

const testConfigText = "version: 1\ncombat:\n  veil: off\n"

func TestStageConfigCopiesTheYamlAndRecordsItsSha(t *testing.T) {
	src := filepath.Join(t.TempDir(), "veil-off.yaml")
	if err := os.WriteFile(src, []byte(testConfigText), 0o600); err != nil {
		t.Fatal(err)
	}
	dst := filepath.Join(t.TempDir(), "cfg")
	jsonPath, rec, err := StageConfig(src, dst)
	if err != nil {
		t.Fatalf("StageConfig: %v", err)
	}
	got, err := os.ReadFile(filepath.Join(dst, "config.yaml"))
	if err != nil || string(got) != testConfigText {
		t.Fatalf("config.yaml = %q, %v; want the given file's bytes", got, err)
	}
	if jsonPath != filepath.Join(dst, "config.json") {
		t.Fatalf("the launcher's --config = %q, want config.json beside the yaml", jsonPath)
	}
	if fi, err := os.Stat(jsonPath); err != nil || fi.Size() != 0 {
		t.Fatalf("config.json: size %v, err %v; want an empty file", fi, err)
	}
	sum := sha256.Sum256([]byte(testConfigText))
	if rec.SHA256 != hex.EncodeToString(sum[:]) {
		t.Fatalf("sha256 = %s, want %s", rec.SHA256, hex.EncodeToString(sum[:]))
	}
	if rec.Path != src {
		t.Fatalf("path = %q, want the given path %q", rec.Path, src)
	}
}

func TestStageConfigRecordsNoContents(t *testing.T) {
	src := filepath.Join(t.TempDir(), "keys.yaml")
	if err := os.WriteFile(src, []byte("secret: hunter2\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	_, rec, err := StageConfig(src, filepath.Join(t.TempDir(), "cfg"))
	if err != nil {
		t.Fatalf("StageConfig: %v", err)
	}
	if strings.Contains(rec.Path+rec.SHA256, "hunter2") || strings.Contains(rec.SHA256, "secret") {
		t.Fatalf("the record carries the contents: %+v", rec)
	}
}

func TestStageConfigRefusesAMissingFileNamingIt(t *testing.T) {
	missing := filepath.Join(t.TempDir(), "no-such.yaml")
	_, _, err := StageConfig(missing, filepath.Join(t.TempDir(), "cfg"))
	if err == nil || !strings.Contains(err.Error(), "config file") {
		t.Fatalf("a missing config: err = %v, want a refusal naming the config file", err)
	}
}

func TestStageConfigRefusesADirectory(t *testing.T) {
	dir := t.TempDir()
	_, _, err := StageConfig(dir, filepath.Join(t.TempDir(), "cfg"))
	if err == nil || !strings.Contains(err.Error(), "not a regular file") {
		t.Fatalf("a directory as config: err = %v, want a refusal: not a regular file", err)
	}
}

func TestStageConfigRefusesAnExistingDestination(t *testing.T) {
	src := filepath.Join(t.TempDir(), "veil-off.yaml")
	if err := os.WriteFile(src, []byte(testConfigText), 0o600); err != nil {
		t.Fatal(err)
	}
	dst := t.TempDir()
	if _, _, err := StageConfig(src, dst); err == nil {
		t.Fatalf("a destination that exists is another run's: StageConfig must refuse %s", dst)
	}
}

func TestTheConfigsDirIsBesideTheRuns(t *testing.T) {
	root := t.TempDir()
	want := filepath.Join(root, "game-harness", "configs")
	if got := ConfigsDir(root); got != want {
		t.Fatalf("ConfigsDir = %q, want %q", got, want)
	}
}
