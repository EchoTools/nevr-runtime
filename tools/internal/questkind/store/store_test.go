package store

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const (
	testFileMode     = 0o600
	apkName          = "store.apk"
	obbName          = "main.obb"
	keystoreName     = "quest.keystore"
	shimName         = "libovrplatformloader.so"
	pinName          = "quest_stock_data.pin"
	obbContent       = "obb bytes for the test"
	shimContent      = "shim bytes"
	keyContent       = "keystore bytes"
	notAZip          = "not a zip"
	wrongShaLine     = "obb_sha256 0000000000000000000000000000000000000000000000000000000000000001\n"
	outputBytes      = 3
	argRecipe        = 0
	argAPK           = 1
	argShim          = 2
	argWorkdir       = 3
	argFirstOptional = 4
)

func sha256Hex(data []byte) string {
	sum := sha256.Sum256(data)
	return hex.EncodeToString(sum[:])
}

func fileSha(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return sha256Hex(data)
}

func writeBytes(t *testing.T, dir, name string, data []byte) string {
	t.Helper()
	path := filepath.Join(dir, name)
	if err := os.WriteFile(path, data, testFileMode); err != nil {
		t.Fatal(err)
	}
	return path
}

func zipBytes(t *testing.T) []byte {
	t.Helper()
	var buf bytes.Buffer
	w := zip.NewWriter(&buf)
	f, err := w.Create("AndroidManifest.xml")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := f.Write([]byte("manifest")); err != nil {
		t.Fatal(err)
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}
	return buf.Bytes()
}

// fixture writes a complete set of inputs, with a stock pin whose obb_sha256 is the OBB's own sha256, and returns them.
func fixture(t *testing.T) Inputs {
	t.Helper()
	dir := t.TempDir()
	obb := []byte(obbContent)
	pin := "obb_sha256 " + sha256Hex(obb) + "\nobb_size 1\n"
	return Inputs{
		APK:      writeBytes(t, dir, apkName, zipBytes(t)),
		OBB:      writeBytes(t, dir, obbName, obb),
		Keystore: writeBytes(t, dir, keystoreName, []byte(keyContent)),
		Shim:     writeBytes(t, dir, shimName, []byte(shimContent)),
		StockPin: writeBytes(t, dir, pinName, []byte(pin)),
	}
}

func TestReadStockOBBShaReadsTheOBBLine(t *testing.T) {
	want := sha256Hex([]byte(obbContent))
	path := writeBytes(t, t.TempDir(), pinName, []byte("obb_size 1\nobb_sha256 "+want+"\n"))
	got, err := ReadStockOBBSha(path)
	if err != nil {
		t.Fatalf("ReadStockOBBSha: %v", err)
	}
	if got != want {
		t.Errorf("got %s, want %s", got, want)
	}
}

func TestReadStockOBBShaRefusesAFileWithoutTheLine(t *testing.T) {
	path := writeBytes(t, t.TempDir(), pinName, []byte("obb_size 1\n"))
	if _, err := ReadStockOBBSha(path); err == nil || !strings.Contains(err.Error(), "obb_sha256") {
		t.Fatalf("ReadStockOBBSha did not name the missing line: %v", err)
	}
}

func TestCheckInputsRefusesAWrongOBBAndNamesBothShas(t *testing.T) {
	in := fixture(t)
	if err := os.WriteFile(in.StockPin, []byte(wrongShaLine), testFileMode); err != nil {
		t.Fatal(err)
	}
	_, err := CheckInputs(in)
	if err == nil {
		t.Fatal("CheckInputs accepted an OBB whose sha256 is not the stock pin")
	}
	if !strings.Contains(err.Error(), "obb") || !strings.Contains(err.Error(), sha256Hex([]byte(obbContent))) {
		t.Errorf("error %q does not name the OBB and its sha256", err)
	}
}

func TestCheckInputsRefusesAMissingInputAndNamesIt(t *testing.T) {
	in := fixture(t)
	in.Keystore = filepath.Join(t.TempDir(), "absent.keystore")
	_, err := CheckInputs(in)
	if err == nil || !strings.Contains(err.Error(), "keystore") {
		t.Fatalf("CheckInputs did not name the missing keystore: %v", err)
	}
}

// A clean clone that lacks the OBB is told which file, which pin and which sha256 it needs (ADR 0054 decision 3).
func TestCheckInputsRefusesAMissingOBBAndNamesItsPinAndSha(t *testing.T) {
	in := fixture(t)
	in.OBB = filepath.Join(t.TempDir(), "absent.obb")
	_, err := CheckInputs(in)
	if err == nil {
		t.Fatal("CheckInputs accepted an OBB that does not exist")
	}
	for _, want := range []string{in.OBB, in.StockPin, sha256Hex([]byte(obbContent))} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("error %q does not contain %q", err, want)
		}
	}
}

func TestCheckInputsRefusesAnAPKThatIsNotAZip(t *testing.T) {
	in := fixture(t)
	in.APK = writeBytes(t, t.TempDir(), apkName, []byte(notAZip))
	_, err := CheckInputs(in)
	if err == nil || !strings.Contains(err.Error(), "apk") {
		t.Fatalf("CheckInputs accepted an APK that is not a zip: %v", err)
	}
}

func TestCheckInputsRecordsTheSHAOfEveryInput(t *testing.T) {
	in := fixture(t)
	m, err := CheckInputs(in)
	if err != nil {
		t.Fatalf("CheckInputs: %v", err)
	}
	if m.Kind != kindName || m.Schema != schemaVersion {
		t.Errorf("manifest kind %q schema %d, want %q %d", m.Kind, m.Schema, kindName, schemaVersion)
	}
	wants := map[string]string{
		"apk":      fileSha(t, in.APK),
		"obb":      fileSha(t, in.OBB),
		"keystore": fileSha(t, in.Keystore),
		"shim":     fileSha(t, in.Shim),
	}
	for name, want := range wants {
		rec, ok := m.Inputs[name]
		if !ok {
			t.Errorf("manifest has no input %s", name)
			continue
		}
		if rec.Sha256 != want {
			t.Errorf("input %s sha256 = %s, want %s", name, rec.Sha256, want)
		}
	}
}

func TestManifestRoundTripsThroughJSON(t *testing.T) {
	in := fixture(t)
	m, err := CheckInputs(in)
	if err != nil {
		t.Fatal(err)
	}
	m.Output = &Record{Path: "out.apk", Sha256: sha256Hex([]byte("out")), Bytes: outputBytes}
	m.Recipe = recipeName
	data, err := json.Marshal(m)
	if err != nil {
		t.Fatal(err)
	}
	var back Manifest
	if err := json.Unmarshal(data, &back); err != nil {
		t.Fatal(err)
	}
	if back.Output == nil || back.Output.Sha256 != m.Output.Sha256 || back.Recipe != recipeName || len(back.Inputs) != len(m.Inputs) {
		t.Errorf("manifest did not round-trip: %+v", back)
	}
}

func TestRecipeArgsAreTheStoreBuildsRepackCall(t *testing.T) {
	args := RecipeArgs("a.apk", "shim.so", "work")
	if args[argRecipe] != recipeName || args[argAPK] != "a.apk" || args[argShim] != "shim.so" || args[argWorkdir] != "work" {
		t.Errorf("args start %v, want the recipe, the APK, the shim and the work directory", args[:argFirstOptional])
	}
	if len(args) != argFirstOptional+recipeOptionalArgs {
		t.Errorf("len(args) = %d, want %d", len(args), argFirstOptional+recipeOptionalArgs)
	}
	for _, a := range args[argFirstOptional:] {
		if a != "" {
			t.Errorf("optional argument %q is not empty", a)
		}
	}
}

func TestSignedOutputIsTheRepacksSignedAPKInItsWorkDirectory(t *testing.T) {
	want := filepath.Join("work", "r15_nevr-sentinel_signed.apk")
	if got := SignedOutput("work"); got != want {
		t.Errorf("SignedOutput = %s, want %s", got, want)
	}
}

func TestReadStockOBBShaRefusesAMalformedValue(t *testing.T) {
	path := writeBytes(t, t.TempDir(), pinName, []byte("obb_sha256 NOT-A-SHA\n"))
	if _, err := ReadStockOBBSha(path); err == nil || !strings.Contains(err.Error(), "obb_sha256") {
		t.Fatalf("ReadStockOBBSha accepted a malformed value: %v", err)
	}
}

func TestCheckInputsRefusesADirectoryAsAnInput(t *testing.T) {
	in := fixture(t)
	in.Keystore = t.TempDir()
	if _, err := CheckInputs(in); err == nil || !strings.Contains(err.Error(), "keystore") || !strings.Contains(err.Error(), "not a regular file") {
		t.Fatalf("CheckInputs accepted a directory as the keystore: %v", err)
	}
}

func TestValidWorkdirRefusesAnAbsoluteOrEscapingPath(t *testing.T) {
	for _, bad := range []string{"/abs/work", "../work", "work/../../up"} {
		if err := ValidWorkdir(bad); err == nil {
			t.Errorf("ValidWorkdir accepted %q", bad)
		}
	}
	for _, good := range []string{"work", "build/quest-store/repack"} {
		if err := ValidWorkdir(good); err != nil {
			t.Errorf("ValidWorkdir refused %q: %v", good, err)
		}
	}
}
