package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/questcompose"
)

const (
	testFileMode = 0o600
	wrongSha     = "0000000000000000000000000000000000000000000000000000000000000002"
	baseEntryA   = "lib/arm64-v8a/a.so"
	baseEntryB   = "lib/arm64-v8a/b.so"
	deltaEntry   = "assets/d.txt"
)

// fileEntry is one entry of a fixture zip: its name and its bytes.
type fileEntry struct {
	name, data string
}

func makeZip(t *testing.T, path string, entries []fileEntry) {
	t.Helper()
	var buf bytes.Buffer
	w := zip.NewWriter(&buf)
	for _, e := range entries {
		f, err := w.Create(e.name)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := f.Write([]byte(e.data)); err != nil {
			t.Fatal(err)
		}
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, buf.Bytes(), testFileMode); err != nil {
		t.Fatal(err)
	}
}

func fileSha(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	sum := sha256.Sum256(data)
	return hex.EncodeToString(sum[:])
}

// fixture writes a base, a delta and a pins file whose pins are the given shas, and returns the paths.
func fixture(t *testing.T, baseSha, deltaSha, constructionSha string) (base, delta, pins, out string) {
	t.Helper()
	dir := t.TempDir()
	base = filepath.Join(dir, "base.apk")
	delta = filepath.Join(dir, "delta.zip")
	makeZip(t, base, []fileEntry{{baseEntryA, "a"}, {baseEntryB, "b1"}})
	makeZip(t, delta, []fileEntry{{baseEntryB, "b2"}, {deltaEntry, "d"}})
	pins = filepath.Join(dir, "pins.cmake")
	content := "set(NEVR_PIN_WAVE2_BASE_SHA256 \"" + baseSha + "\")\n" +
		"set(NEVR_PIN_RELEASE_DELTA_C32EC08C5D_SHA256 \"" + deltaSha + "\")\n" +
		"set(NEVR_PIN_REFERENCE_CONSTRUCTION_SHA256 \"" + constructionSha + "\")\n"
	if err := os.WriteFile(pins, []byte(content), testFileMode); err != nil {
		t.Fatal(err)
	}
	return base, delta, pins, filepath.Join(dir, "reference.apk")
}

// expectedConstruction composes the fixture once, into its own directory, and returns the output's sha256.
func expectedConstruction(t *testing.T, base, delta string) string {
	t.Helper()
	res, err := questcompose.Compose(base, delta, filepath.Join(t.TempDir(), "expected.apk"))
	if err != nil {
		t.Fatal(err)
	}
	return res.SHA256
}

func runCompose(args ...string) (int, string, string) {
	var stdout, stderr bytes.Buffer
	code := run(append([]string{"compose"}, args...), &stdout, &stderr)
	return code, stdout.String(), stderr.String()
}

func TestComposeRefusesAWrongBasePinAndWritesNothing(t *testing.T) {
	base, delta, _, _ := fixture(t, "", "", "")
	baseSha := fileSha(t, base)
	deltaSha := fileSha(t, delta)
	constructionSha := expectedConstruction(t, base, delta)
	_, _, pins, out := fixture(t, wrongSha, deltaSha, constructionSha)
	code, _, stderr := runCompose("--base", base, "--delta", delta, "--pins", pins, "--out", out)
	if code != exitFailure {
		t.Fatalf("exit %d, want %d", code, exitFailure)
	}
	if !strings.Contains(stderr, "WAVE2_BASE") || !strings.Contains(stderr, baseSha) {
		t.Errorf("stderr %q does not name the base pin and the file's sha %s", stderr, baseSha)
	}
	if _, err := os.Stat(out); err == nil {
		t.Errorf("a refused composition wrote %s", out)
	}
}

func TestComposeRefusesAWrongConstructionPinAndRemovesTheOutput(t *testing.T) {
	base, delta, _, _ := fixture(t, "", "", "")
	_, _, pins, out := fixture(t, fileSha(t, base), fileSha(t, delta), wrongSha)
	code, _, stderr := runCompose("--base", base, "--delta", delta, "--pins", pins, "--out", out)
	if code != exitFailure {
		t.Fatalf("exit %d, want %d", code, exitFailure)
	}
	if !strings.Contains(stderr, "REFERENCE_CONSTRUCTION") {
		t.Errorf("stderr %q does not name the construction pin", stderr)
	}
	if _, err := os.Stat(out); err == nil {
		t.Errorf("the output of a mismatched construction was left at %s", out)
	}
}

func TestComposePrintsTheCountsAndTheShaWhenEveryPinMatches(t *testing.T) {
	base, delta, _, _ := fixture(t, "", "", "")
	want := expectedConstruction(t, base, delta)
	_, _, pins, out := fixture(t, fileSha(t, base), fileSha(t, delta), want)
	code, stdout, stderr := runCompose("--base", base, "--delta", delta, "--pins", pins, "--out", out)
	if code != exitOK {
		t.Fatalf("exit %d, stderr %q", code, stderr)
	}
	if !strings.Contains(stdout, `"sha256":"`+want+`"`) {
		t.Errorf("stdout %q does not carry the sha %s", stdout, want)
	}
	if fileSha(t, out) != want {
		t.Errorf("the written file does not have the pinned sha")
	}
}

func TestComposeRequiresThePinsFlag(t *testing.T) {
	base, delta, _, out := fixture(t, "", "", "")
	code, _, _ := runCompose("--base", base, "--delta", delta, "--out", out)
	if code != exitUsage {
		t.Fatalf("exit %d without --pins, want %d", code, exitUsage)
	}
}
