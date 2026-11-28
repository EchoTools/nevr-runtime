package spec

import (
	"archive/zip"
	"crypto/sha256"
	"encoding/hex"
	"flag"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/questrepack/repackfixture"
)

// referenceAPK is the real pinned combat base, given as an argument (go test ... -args -reference-apk=<path>); the test that
// reads it is skipped without it. Nothing here reads an environment variable.
var referenceAPK = flag.String("reference-apk", "", "the pinned combat base (tools/quest_release_base.py REFERENCE_APK_SHA256)")

const (
	fixtureMode  = 0o600
	stampEntry   = "lib/arm64-v8a/libnevr_build_variant.so"
	submatchBody = 1
	// afkPackage is the package the pinned base carries before the reference-base rename (incident I13), written out
	// here and not read from questapk.DefaultFrom, so the test does not share a constant with the code it checks.
	afkPackage = "com.readyatdawn.afk"
	// fixtureVersionCode is the versionCode of the manifest the real-aapt2 test builds; its value is not read.
	fixtureVersionCode = 62000381
)

// signedEntries are what every signed repack holds whatever its base: our signature, the manifest, the game library.
var signedEntries = []string{
	"META-INF/MANIFEST.MF", "META-INF/NEVR.SF", "META-INF/NEVR.RSA", "AndroidManifest.xml", "classes.dex",
	"lib/arm64-v8a/libr15.so",
}

// writeCombatAPK writes a fixture APK in dir: each named entry with its own name as its bytes, and the stamp entry holding
// stamp. Its badging names Combat.Package and the product's label, ProductLabel; a test that wants another package or
// label sets it after.
func writeCombatAPK(t *testing.T, dir string, stamp string, names ...string) string {
	t.Helper()
	path := filepath.Join(dir, "signed.apk")
	f, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_WRONLY, fixtureMode)
	if err != nil {
		t.Fatal(err)
	}
	zw := zip.NewWriter(f)
	add := func(name string, data []byte) {
		w, err := zw.Create(name)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := w.Write(data); err != nil {
			t.Fatal(err)
		}
	}
	for _, n := range names {
		add(n, []byte(n))
	}
	add(stampEntry, []byte(stamp))
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		t.Fatal(err)
	}
	setBadging(path, badgingWith(Combat.Package, ProductLabel))
	return path
}

func join(parts ...[]string) []string {
	var out []string
	for _, p := range parts {
		out = append(out, p...)
	}
	return out
}

// refusalText is every refusal as text, so a test can ask whether one names an item whatever the Refusal's fields are.
func refusalText(refusals []Refusal) string {
	return fmt.Sprintf("%+v", refusals)
}

// dirNames lists dir, to show a check wrote nothing beside the APK it read.
func dirNames(t *testing.T, dir string) []string {
	t.Helper()
	entries, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	var out []string
	for _, e := range entries {
		out = append(out, e.Name())
	}
	return out
}

// Class A, incident I1: the combat stamp on a store base. The signed store repack carries our signature and even the redirect
// libraries, but none of the reference build's entries; each missing one is named.
func TestCombatStoreBaseRefused(t *testing.T) {
	dir := t.TempDir()
	apk := writeCombatAPK(t, dir, Combat.Stamp, join(signedEntries, Combat.Libs)...)
	refusals := Check(Combat, apk)
	if len(refusals) == 0 {
		t.Fatalf("a combat-stamped store-base APK passed the combat check")
	}
	text := refusalText(refusals)
	for _, want := range []string{referenceSwitchEntry, referenceAssetPatch} {
		if !strings.Contains(text, want) {
			t.Errorf("the refusal does not name the missing reference entry %s: %s", want, text)
		}
	}
	if got := dirNames(t, dir); len(got) != 1 {
		t.Errorf("the check wrote beside the APK: %v", got)
	}
}

// Class A on the base itself: a store-shaped file given as the combat base is not the pinned base, and the refusal names
// the pin (its name or its sha256).
func TestCombatStoreBaseFileRefusedByCheckBase(t *testing.T) {
	dir := t.TempDir()
	base := writeCombatAPK(t, dir, "", signedEntries...)
	text := refusalText(CheckBase(Combat, base))
	if text == refusalText(nil) {
		t.Fatalf("a store-shaped base passed CheckBase for the combat pin %s", Combat.BaseSHA256)
	}
	if !strings.Contains(text, Combat.BasePin) && !strings.Contains(text, Combat.BaseSHA256) {
		t.Errorf("the base refusal names neither the pin %s nor its sha256 %s: %s", Combat.BasePin, Combat.BaseSHA256, text)
	}
	if got := dirNames(t, dir); len(got) != 1 {
		t.Errorf("CheckBase wrote beside the base: %v", got)
	}
}

// The combat kind is registered under its name.
func TestCombatIsRegistered(t *testing.T) {
	got, err := Get(combatKind)
	if err != nil {
		t.Fatalf("Get(%q): %v", combatKind, err)
	}
	if fmt.Sprintf("%+v", got) != fmt.Sprintf("%+v", Combat) {
		t.Fatalf("Get(%q) = %+v, want Combat %+v", combatKind, got, Combat)
	}
}

// Class B, incidents I3 and I11: the combat stamp and the reference entries, with none of the nine redirect libraries. The
// refusal names the first one, and does not blame the reference entries the APK holds.
func TestCombatStampWithoutRedirectLibrariesRefused(t *testing.T) {
	dir := t.TempDir()
	apk := writeCombatAPK(t, dir, Combat.Stamp, join(signedEntries, Combat.MustHold)...)
	refusals := Check(Combat, apk)
	if len(refusals) == 0 {
		t.Fatalf("a combat-stamped APK with no redirect libraries passed the combat check")
	}
	text := refusalText(refusals)
	if len(Combat.Libs) == 0 || !strings.Contains(text, Combat.Libs[0]) {
		t.Errorf("the refusal does not name the first missing redirect library %v: %s", Combat.Libs, text)
	}
	for _, held := range Combat.MustHold {
		if strings.Contains(text, held) {
			t.Errorf("the refusal names %s, which the APK holds: %s", held, text)
		}
	}
	if got := dirNames(t, dir); len(got) != 1 {
		t.Errorf("the check wrote beside the APK: %v", got)
	}
}

// The store APK's own signature still in the APK is the store APK, not a repack of the reference base: each name is refused.
func TestCombatStoreSignatureRefused(t *testing.T) {
	for _, marker := range []string{storeSignatureRSA, storeSignatureSF} {
		t.Run(marker, func(t *testing.T) {
			apk := writeCombatAPK(t, t.TempDir(), Combat.Stamp, join(signedEntries, Combat.MustHold, Combat.Libs, []string{marker})...)
			text := refusalText(Check(Combat, apk))
			if !strings.Contains(text, marker) {
				t.Errorf("an APK holding the store's %s was not refused by name: %s", marker, text)
			}
		})
	}
}

// The reference base's entries, the nine redirect libraries and the combat stamp: no refusal.
func TestCombatCleanPasses(t *testing.T) {
	apk := writeCombatAPK(t, t.TempDir(), combatStamp, join(signedEntries, []string{referenceSwitchEntry, referenceAssetPatch},
		questRedirectNames(t))...)
	if refusals := Check(Combat, apk); len(refusals) != 0 {
		t.Fatalf("a clean combat APK was refused: %s", refusalText(refusals))
	}
}

// questRedirectNames are the redirect library entries read from the C++ the combat area runs: kHashes in
// src/quest/combat/script_redirect_list.h and the tail RedirectName writes, kRedirectTail in
// src/quest/plugin/script_redirect.h (read with the pattern tools/internal/questwiring/script_redirect_suffix_test.go uses).
func questRedirectNames(t *testing.T) []string {
	t.Helper()
	root := repackfixture.RepoRoot(t)
	header := readText(t, filepath.Join(root, "src", "quest", "combat", "script_redirect_list.h"))
	block := regexp.MustCompile(`(?s)kHashes\[\] = \{(.*?)\};`).FindStringSubmatch(header)
	if block == nil {
		t.Fatalf("kHashes not found in script_redirect_list.h")
	}
	source := readText(t, filepath.Join(root, "src", "quest", "plugin", "script_redirect.h"))
	tail := regexp.MustCompile(`inline constexpr char kRedirectTail\[\] = "([^"]*)";`).FindStringSubmatch(source)
	if tail == nil {
		t.Fatalf("RedirectName's kRedirectTail not found in script_redirect.h")
	}
	var out []string
	for _, m := range regexp.MustCompile(`0x([0-9a-f]{16})ULL`).FindAllStringSubmatch(block[submatchBody], -1) {
		out = append(out, "lib/arm64-v8a/lib"+m[submatchBody]+tail[submatchBody])
	}
	return out
}

func readText(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return string(data)
}

// Combat.Libs is the list the combat area registers, under the name it opens.
func TestCombatLibsAreTheRegisteredRedirects(t *testing.T) {
	want := questRedirectNames(t)
	if fmt.Sprint(Combat.Libs) != fmt.Sprint(want) {
		t.Fatalf("Combat.Libs %v, the combat area registers %v", Combat.Libs, want)
	}
}

// pythonConstant is the body of NAME = ... in tools/quest_release_base.py, up to the end of its line.
func pythonConstant(t *testing.T, name string) string {
	t.Helper()
	text := readText(t, filepath.Join(repackfixture.RepoRoot(t), "tools", "quest_release_base.py"))
	m := regexp.MustCompile(`(?m)^` + name + ` = (.*)$`).FindStringSubmatch(text)
	if m == nil {
		t.Fatalf("%s not found in tools/quest_release_base.py", name)
	}
	return m[submatchBody]
}

func TestCombatBaseIsThePythonPin(t *testing.T) {
	if got := pythonConstant(t, "REFERENCE_APK_SHA256"); got != `"`+Combat.BaseSHA256+`"` {
		t.Fatalf("Combat.BaseSHA256 %s, quest_release_base.py REFERENCE_APK_SHA256 = %s", Combat.BaseSHA256, got)
	}
}

func TestCombatMustHoldIsThePythonReferenceEntries(t *testing.T) {
	quoted := make([]string, 0, len(Combat.MustHold))
	for _, n := range Combat.MustHold {
		quoted = append(quoted, `"`+n+`"`)
	}
	if got, want := pythonConstant(t, "REFERENCE_ENTRIES"), "("+strings.Join(quoted, ", ")+")"; got != want {
		t.Fatalf("Combat.MustHold %v, quest_release_base.py REFERENCE_ENTRIES = %s", Combat.MustHold, got)
	}
}

// Skipped unless -reference-apk names the real pinned base: its sha256 is the pin, and it holds every MustHold entry and none
// of MustNotHold (a fact about the base, not about a signed APK).
func TestCombatRealReferenceBaseSkippedUnlessGiven(t *testing.T) {
	if *referenceAPK == "" {
		t.Skip("no -reference-apk given: the real pinned combat base is not exercised")
	}
	f, err := os.Open(*referenceAPK)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		t.Fatal(err)
	}
	if got := hex.EncodeToString(h.Sum(nil)); got != Combat.BaseSHA256 {
		t.Fatalf("%s: sha256 %s, the combat pin %s is %s", *referenceAPK, got, Combat.BasePin, Combat.BaseSHA256)
	}
	zr, err := zip.OpenReader(*referenceAPK)
	if err != nil {
		t.Fatal(err)
	}
	defer zr.Close()
	held := map[string]bool{}
	for _, e := range zr.File {
		held[e.Name] = true
	}
	for _, n := range Combat.MustHold {
		if !held[n] {
			t.Errorf("the pinned base lacks %s", n)
		}
	}
	for _, n := range Combat.MustNotHold {
		if held[n] {
			t.Errorf("the pinned base holds %s", n)
		}
	}
}

// cleanCombatAPK is a combat APK every entry rule passes: the reference base's entries, the nine redirect libraries and
// the combat stamp.
func cleanCombatAPK(t *testing.T) string {
	t.Helper()
	return writeCombatAPK(t, t.TempDir(), combatStamp, join(signedEntries, []string{referenceSwitchEntry, referenceAssetPatch},
		questRedirectNames(t))...)
}

// Incident I13: a combat APK built from the pinned base without the reference-base rename carries com.readyatdawn.afk,
// and the headset refuses it (INSTALL_FAILED_UPDATE_INCOMPATIBLE). Check refuses it, naming both packages.
func TestCombatAfkPackageRefused(t *testing.T) {
	apk := cleanCombatAPK(t)
	setBadging(apk, badgingWith(afkPackage, ProductLabel))
	refusals := Check(Combat, apk)
	if len(refusals) != 1 {
		t.Fatalf("want one refusal for the afk package, got %d: %s", len(refusals), refusalText(refusals))
	}
	for _, want := range []string{afkPackage, Combat.Package} {
		if !strings.Contains(refusals[0].Reason, want) {
			t.Errorf("the package refusal %q does not name %s", refusals[0].Reason, want)
		}
	}
}

// A badging package line naming com.readyatdawn.r15, the handover APK's package (a trimmed fixture), with the product's
// application line: the package and label rules pass it.
func TestCombatR15PackagePasses(t *testing.T) {
	if Combat.Package != realPackage {
		t.Fatalf("Combat.Package %q, the headset installs %q", Combat.Package, realPackage)
	}
	apk := cleanCombatAPK(t)
	setBadging(apk, realBadgingLine+"\napplication: label='"+ProductLabel+"' icon=''\n")
	if refusals := Check(Combat, apk); len(refusals) != 0 {
		t.Fatalf("a combat APK with package %s was refused: %s", realPackage, refusalText(refusals))
	}
}

// Real aapt2 on a small APK holding the store-like manifest (package com.readyatdawn.r15): the default readBadging and
// the parse agree with aapt2's own output. Skipped when aapt2 is not installed; the canned-text tests always run.
func TestAapt2BadgingOfAFixtureManifest(t *testing.T) {
	if _, err := exec.LookPath("aapt2"); err != nil {
		t.Skip("aapt2 is not on this machine")
	}
	path := filepath.Join(t.TempDir(), "manifest.apk")
	f, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_WRONLY, fixtureMode)
	if err != nil {
		t.Fatal(err)
	}
	zw := zip.NewWriter(f)
	w, err := zw.Create(manifestEntry)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := w.Write(repackfixture.StoreManifest(fixtureVersionCode)); err != nil {
		t.Fatal(err)
	}
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		t.Fatal(err)
	}
	badging, err := aapt2Badging(path)
	if err != nil {
		t.Fatal(err)
	}
	if got, err := badgingPackage(badging); err != nil || got != Combat.Package {
		t.Fatalf("aapt2 badging package = %q, %v; want %q (badging: %s)", got, err, Combat.Package, badging)
	}
}

// aapt2 on a file that is no APK fails, and the default readBadging returns that failure as an error, not empty text.
func TestAapt2BadgingOfANonAPKIsAnError(t *testing.T) {
	if _, err := exec.LookPath("aapt2"); err != nil {
		t.Skip("aapt2 is not on this machine")
	}
	path := filepath.Join(t.TempDir(), "not.apk")
	if err := os.WriteFile(path, []byte(notZipText), fixtureMode); err != nil {
		t.Fatal(err)
	}
	if text, err := aapt2Badging(path); err == nil {
		t.Fatalf("aapt2 badging of a non-APK returned no error: %q", text)
	}
}

// Incident I13's label: the combat APK repacked from the pinned base without the rename also carried the base's own
// launcher label, "Echo Combat (port)". The combat kind names the product's label, and Check refuses that one, once,
// naming both labels.
func TestCombatWrongLabelRefused(t *testing.T) {
	if Combat.Label != echoVRLabel {
		t.Errorf("Combat.Label %q, want %q", Combat.Label, echoVRLabel)
	}
	apk := cleanCombatAPK(t)
	setBadging(apk, badgingWith(Combat.Package, referenceLabel))
	refusals := Check(Combat, apk)
	want := `label is "` + referenceLabel + `", the kind wants "` + echoVRLabel + `"`
	if len(refusals) != 1 || refusals[0].Entry != manifestEntry || refusals[0].Reason != want {
		t.Fatalf("want one refusal %q about %s, got %d: %s", want, manifestEntry, len(refusals), refusalText(refusals))
	}
}
