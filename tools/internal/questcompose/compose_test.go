package questcompose

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
)

const (
	baseA        = "lib/arm64-v8a/a.so"
	baseB        = "lib/arm64-v8a/b.so"
	baseC        = "lib/arm64-v8a/c.so"
	baseManifest = "META-INF/MANIFEST.MF"
	deltaD       = "assets/d.txt"
	fixtureA     = "base-a bytes"
	fixtureB1    = "base-b bytes"
	fixtureB2    = "delta-b bytes"
	fixtureC     = "base-c bytes"
	fixtureD     = "delta-d bytes"
	testFileMode = 0o600
	wantEntries  = 4
	wantReplaced = 1
	wantAdded    = 1
	wantDropped  = 1
	storedBytes  = "stored bytes to corrupt"
	flipMask     = 0xFF
	// deltaOnlyCount names the delta holds alone. A map of up to eight entries keeps its insertion order up to a rotation, so
	// the count must be above that: with sixteen, the map's iteration order is set by hashing with a random seed.
	deltaOnlyCount  = 16
	deltaStride     = 7 // coprime with deltaOnlyCount, so i*deltaStride % deltaOnlyCount is a permutation of 0..15
	deltaNamePrefix = "assets/z"
	deltaNameSuffix = ".txt"
)

type entry struct {
	name, data string
}

// writeZip writes a zip with the given entries, in order, to a file in a temporary directory and returns its path.
func writeZip(t *testing.T, name string, entries []entry) string {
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
	path := filepath.Join(t.TempDir(), name)
	if err := os.WriteFile(path, buf.Bytes(), testFileMode); err != nil {
		t.Fatal(err)
	}
	return path
}

// readEntries returns the output's entries in order, by name, with their bytes.
func readEntries(t *testing.T, path string) ([]string, map[string]string, map[string]zip.FileHeader) {
	t.Helper()
	r, err := zip.OpenReader(path)
	if err != nil {
		t.Fatal(err)
	}
	defer r.Close()
	var names []string
	data := map[string]string{}
	headers := map[string]zip.FileHeader{}
	for _, f := range r.File {
		names = append(names, f.Name)
		rc, err := f.Open()
		if err != nil {
			t.Fatal(err)
		}
		b, err := io.ReadAll(rc)
		rc.Close()
		if err != nil {
			t.Fatal(err)
		}
		data[f.Name] = string(b)
		headers[f.Name] = f.FileHeader
	}
	return names, data, headers
}

func fixtures(t *testing.T) (string, string) {
	base := writeZip(t, "base.apk", []entry{
		{baseA, fixtureA},
		{baseManifest, "Manifest-Version: 1.0\n"},
		{baseB, fixtureB1},
		{baseC, fixtureC},
	})
	delta := writeZip(t, "delta.zip", []entry{
		{baseB, fixtureB2},
		{deltaD, fixtureD},
	})
	return base, delta
}

func TestComposeDropsMetaInfReplacesAndAddsInOrder(t *testing.T) {
	base, delta := fixtures(t)
	out := filepath.Join(t.TempDir(), "out.apk")
	res, err := Compose(base, delta, out)
	if err != nil {
		t.Fatalf("Compose: %v", err)
	}
	names, data, _ := readEntries(t, out)
	wantNames := []string{baseA, baseB, baseC, deltaD}
	if !reflect.DeepEqual(names, wantNames) {
		t.Errorf("names = %v, want %v", names, wantNames)
	}
	if data[baseB] != fixtureB2 {
		t.Errorf("%s = %q, want the delta's bytes %q", baseB, data[baseB], fixtureB2)
	}
	if data[baseA] != fixtureA || data[baseC] != fixtureC {
		t.Errorf("entries the delta does not hold must keep the base's bytes")
	}
	if res.Entries != wantEntries || res.Replaced != wantReplaced || res.Added != wantAdded || res.Dropped != wantDropped {
		t.Errorf("counts = %+v, want entries 4, replaced 1, added 1, dropped 1", res)
	}
}

func TestComposeIsDeterministic(t *testing.T) {
	base, delta := fixtures(t)
	first, err := Compose(base, delta, filepath.Join(t.TempDir(), "first.apk"))
	if err != nil {
		t.Fatal(err)
	}
	second, err := Compose(base, delta, filepath.Join(t.TempDir(), "second.apk"))
	if err != nil {
		t.Fatal(err)
	}
	if first.SHA256 != second.SHA256 {
		t.Fatalf("two compositions of the same inputs differ: %s and %s", first.SHA256, second.SHA256)
	}
}

func TestComposeStoresEntriesWithTheFixedTime(t *testing.T) {
	base, delta := fixtures(t)
	out := filepath.Join(t.TempDir(), "out.apk")
	if _, err := Compose(base, delta, out); err != nil {
		t.Fatal(err)
	}
	_, _, headers := readEntries(t, out)
	for name, h := range headers {
		if h.Method != zip.Store {
			t.Errorf("%s: method %d, want stored (%d)", name, h.Method, zip.Store)
		}
		if !h.Modified.Equal(FixedTime) {
			t.Errorf("%s: modified %v, want the fixed %v", name, h.Modified, FixedTime)
		}
	}
}

func TestComposeOutputSHAIsTheSHAOfTheFile(t *testing.T) {
	base, delta := fixtures(t)
	out := filepath.Join(t.TempDir(), "out.apk")
	res, err := Compose(base, delta, out)
	if err != nil {
		t.Fatal(err)
	}
	bytesOut, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	sum := sha256.Sum256(bytesOut)
	if got := hex.EncodeToString(sum[:]); got != res.SHA256 {
		t.Fatalf("Result.SHA256 = %s, the file's sha256 is %s", res.SHA256, got)
	}
}

func TestComposeRefusesAMetaInfEntryInTheDelta(t *testing.T) {
	base := writeZip(t, "base.apk", []entry{{baseA, fixtureA}})
	delta := writeZip(t, "delta.zip", []entry{{baseManifest, "x"}})
	out := filepath.Join(t.TempDir(), "out.apk")
	_, err := Compose(base, delta, out)
	if err == nil || !strings.Contains(err.Error(), "META-INF") {
		t.Fatalf("Compose did not refuse a META-INF entry in the delta: %v", err)
	}
	if _, statErr := os.Stat(out); statErr == nil {
		t.Errorf("a refused composition left an output file")
	}
}

func TestComposeRefusesADuplicateNameInTheDelta(t *testing.T) {
	base := writeZip(t, "base.apk", []entry{{baseA, fixtureA}})
	delta := writeZip(t, "delta.zip", []entry{{deltaD, fixtureD}, {deltaD, fixtureD}})
	_, err := Compose(base, delta, filepath.Join(t.TempDir(), "out.apk"))
	if err == nil || !strings.Contains(err.Error(), deltaD) {
		t.Fatalf("Compose did not refuse the duplicate delta name %s: %v", deltaD, err)
	}
}

func TestComposeRefusesAnExistingOutput(t *testing.T) {
	base, delta := fixtures(t)
	out := writeZip(t, "existing.apk", []entry{{baseA, "keep"}})
	if _, err := Compose(base, delta, out); err == nil {
		t.Fatal("Compose overwrote an existing output")
	}
	data, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Contains(data, []byte("keep")) {
		t.Errorf("the existing output was changed")
	}
}

func TestComposeRefusesANonZipInput(t *testing.T) {
	base, _ := fixtures(t)
	notZip := filepath.Join(t.TempDir(), "not.zip")
	if err := os.WriteFile(notZip, []byte("plain text, not a zip"), testFileMode); err != nil {
		t.Fatal(err)
	}
	if _, err := Compose(notZip, base, filepath.Join(t.TempDir(), "out.apk")); err == nil {
		t.Fatal("Compose accepted a file that is not a zip")
	}
}

// The delta-only names come in a permuted order: the output must keep the delta's order, not the order of a map.
func TestComposeAddsTheDeltaOnlyNamesInTheDeltasOrder(t *testing.T) {
	base := writeZip(t, "base.apk", []entry{{baseA, fixtureA}})
	var added []string
	var deltaEntries []entry
	for i := 0; i < deltaOnlyCount; i++ {
		name := fmt.Sprintf("%s%02d%s", deltaNamePrefix, (i*deltaStride)%deltaOnlyCount, deltaNameSuffix)
		added = append(added, name)
		deltaEntries = append(deltaEntries, entry{name, name})
	}
	delta := writeZip(t, "delta.zip", deltaEntries)
	out := filepath.Join(t.TempDir(), "out.apk")
	if _, err := Compose(base, delta, out); err != nil {
		t.Fatal(err)
	}
	names, _, _ := readEntries(t, out)
	want := append([]string{baseA}, added...)
	if !reflect.DeepEqual(names, want) {
		t.Errorf("names = %v, want the base first, then the delta-only names in the delta's order: %v", names, want)
	}
}

func TestComposeRefusesADuplicateNameInTheBase(t *testing.T) {
	base := writeZip(t, "base.apk", []entry{{baseA, fixtureA}, {baseA, "again"}})
	delta := writeZip(t, "delta.zip", []entry{{deltaD, fixtureD}})
	out := filepath.Join(t.TempDir(), "out.apk")
	_, err := Compose(base, delta, out)
	if err == nil || !strings.Contains(err.Error(), baseA) {
		t.Fatalf("Compose did not refuse the duplicate base name %s: %v", baseA, err)
	}
	if _, statErr := os.Stat(out); statErr == nil {
		t.Errorf("a refused composition wrote %s", out)
	}
}

// A stored entry whose bytes no longer match its CRC cannot be copied: the composition must fail and remove the output it
// created, not leave a partial zip behind.
func TestComposeRemovesItsOutputWhenAnEntryCannotBeRead(t *testing.T) {
	dir := t.TempDir()
	var buf bytes.Buffer
	w := zip.NewWriter(&buf)
	f, err := w.CreateHeader(&zip.FileHeader{Name: baseA, Method: zip.Store})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := f.Write([]byte(storedBytes)); err != nil {
		t.Fatal(err)
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}
	raw := buf.Bytes()
	at := bytes.Index(raw, []byte(storedBytes))
	if at < 0 {
		t.Fatal("the stored bytes are not in the zip")
	}
	raw[at] ^= flipMask
	base := filepath.Join(dir, "base.apk")
	if err := os.WriteFile(base, raw, testFileMode); err != nil {
		t.Fatal(err)
	}
	delta := writeZip(t, "delta.zip", []entry{{deltaD, fixtureD}})
	out := filepath.Join(dir, "out.apk")
	if _, err := Compose(base, delta, out); err == nil {
		t.Fatal("Compose accepted an entry whose bytes do not match its CRC")
	}
	if _, statErr := os.Stat(out); statErr == nil {
		t.Errorf("a failed composition left %s behind", out)
	}
}
