package spec

import (
	"regexp"
	"strings"
	"testing"
)

// The helpers the kind tests share. The entry names here are written out, not read from the kind files, so a kind
// that drops or renames an entry fails its own tests.
const (
	// afkPackage, the package the pinned base carries before its rename (incident I13), is combat_test.go's.
	// r15Package and echoVRLabel are the product's package and launcher label, written out.
	r15Package  = "com.readyatdawn.r15"
	echoVRLabel = "Echo VR"
	// referenceLabel is the pinned base's own launcher label before its rename.
	referenceLabel = "Echo Combat (port)"
	// pinnedSHA256 is the pinned reference base's sha256, written out.
	pinnedSHA256 = "6e37968da6c170231a05f19714fe19606715c375d7cce4a28680011187e4516c"
	// pinName is the pin's name (ADR 0054 decision 1).
	pinName = "REFERENCE_APK"
	// kindStoreText is a store APK's bytes, which are not the pinned base.
	kindStoreText = "a store apk is not the reference"
	// The entry names a kind's APK is built from.
	kManifest   = "AndroidManifest.xml"
	kSwitchList = "assets/afk_default_on.txt"
	kAssetPatch = "lib/arm64-v8a/libassetpatch.so"
	kVrApi      = "lib/arm64-v8a/libvrapi.so"
	kLibR15     = "lib/arm64-v8a/libr15.so"
	kShim       = "lib/arm64-v8a/libovrplatformloader.so"
	kOrigLoader = "lib/arm64-v8a/libovrplatformloader_orig.so"
	kRuntime    = "lib/arm64-v8a/libnevr-runtime.so"
	kStamp      = "lib/arm64-v8a/libnevr_build_variant.so"
	// kDeletedPlugin is the deleted combat plugin's library, spelled in parts (#2189), and kDeletedWord its variant word.
	kDeletedPlugin  = "lib/arm64-v8a/lib" + kDeletedWord + ".so"
	kDeletedWord    = "q1" + "5t"
	kPluginManifest = "lib/arm64-v8a/libnevr_plugin_manifest.so"
	// kindPlainShim is a shim with no observe mark.
	kindPlainShim = "\x7fELF shim"
	// pinSubmatch is the group of the pin regexp that holds the sha256.
	pinSubmatch = 1
)

// shippedMustHold is every entry a repacked kind (release, observe, profiling) must hold: the base's entries the repack
// keeps and the ones it stages. The stamp is checked by its own rule.
var shippedMustHold = []string{kManifest, kSwitchList, kAssetPatch, kVrApi, kLibR15, kShim, kOrigLoader, kRuntime}

// kindMarkedShim is a shim holding the NUL-bounded observe mark.
func kindMarkedShim() []byte { return []byte("\x7fELF\x00nevr_observe_build\x00") }

// shippedBuild is the entries of a repacked APK, with the stamp and the shim given.
func shippedBuild(stamp string, shim []byte) map[string][]byte {
	entries := map[string][]byte{}
	for _, name := range shippedMustHold {
		entries[name] = []byte(name)
	}
	entries[kShim] = shim
	entries[kStamp] = []byte(stamp)
	return entries
}

// writeKindAPK writes an APK holding entries whose badging reads pkg and label, and returns its path.
func writeKindAPK(t *testing.T, entries map[string][]byte, pkg, label string) string {
	t.Helper()
	path := writeAPK(t, entries)
	setBadging(path, badgingWith(pkg, label))
	return path
}

// writeProductAPK writes an APK holding entries with the product's package and label.
func writeProductAPK(t *testing.T, entries map[string][]byte) string {
	t.Helper()
	return writeKindAPK(t, entries, r15Package, echoVRLabel)
}

// refusalsMention reports whether some refusal names every part in its entry or its reason.
func refusalsMention(rs []Refusal, parts ...string) bool {
	for _, r := range rs {
		text := r.Entry + " " + r.Reason
		ok := true
		for _, p := range parts {
			if !strings.Contains(text, p) {
				ok = false
			}
		}
		if ok {
			return true
		}
	}
	return false
}

// mustGet is the registered spec of kind.
func mustGet(t *testing.T, kind string) Spec {
	t.Helper()
	s, err := Get(kind)
	if err != nil {
		t.Fatal(err)
	}
	return s
}

// releaseToolPin is REFERENCE_APK_SHA256 as tools/quest_release_base.py holds it, the pin `prepare` refuses any other
// base for.
func releaseToolPin(t *testing.T) string {
	t.Helper()
	m := regexp.MustCompile(`(?m)^REFERENCE_APK_SHA256 = "([0-9a-f]+)"$`).FindStringSubmatch(
		repoFile(t, "tools", "quest_release_base.py"))
	if m == nil {
		t.Fatal("tools/quest_release_base.py holds no REFERENCE_APK_SHA256 line")
	}
	return m[pinSubmatch]
}

// checkCommonShape holds a kind's base pin, switch list, package and label to their written-out values and to the
// release tool's pin. Every kind names the product's package (register refuses none); a shipped kind also names the
// label, and an Input kind none (Check reads neither for it).
func checkCommonShape(t *testing.T, s Spec) {
	t.Helper()
	if s.BasePin != pinName || s.BaseSHA256 != pinnedSHA256 {
		t.Errorf("%s: base %s %s, want %s %s", s.Kind, s.BasePin, s.BaseSHA256, pinName, pinnedSHA256)
	}
	if got := releaseToolPin(t); s.BaseSHA256 != got {
		t.Errorf("%s: base sha256 %s is not the release tool's pin %s", s.Kind, s.BaseSHA256, got)
	}
	if s.SwitchList != "source" {
		t.Errorf("%s: switch list %q, want source (the base's own list)", s.Kind, s.SwitchList)
	}
	wantLabel := echoVRLabel
	if s.Input {
		wantLabel = ""
	}
	if s.Package != r15Package || s.Label != wantLabel {
		t.Errorf("%s: package %q label %q, want %q %q", s.Kind, s.Package, s.Label, r15Package, wantLabel)
	}
}

// checkBaseRefusesAStore holds CheckBase of a kind to refuse a file that is not the pinned base, naming the pin and its
// sha256 (incident I1's class: a store or composed base).
func checkBaseRefusesAStore(t *testing.T, s Spec) {
	t.Helper()
	rs := CheckBase(s, writeBase(t, []byte(kindStoreText)))
	if !refusalsMention(rs, pinName, pinnedSHA256, shaHex([]byte(kindStoreText))) {
		t.Errorf("%s: a store base not refused with the pin and both sha256s named:\n%s", s.Kind, refusalsText(rs))
	}
}

// checkI13 holds a kind to incident I13: its APK as it should be passes, and the same APK with the pinned base's
// package and label (the build that skipped the rename) is refused, each refusal quoting both values.
func checkI13(t *testing.T, s Spec, entries map[string][]byte) {
	t.Helper()
	if rs := Check(s, writeProductAPK(t, entries)); len(rs) != 0 {
		t.Fatalf("%s: the good APK is refused:\n%s", s.Kind, refusalsText(rs))
	}
	rs := Check(s, writeKindAPK(t, entries, afkPackage, referenceLabel))
	if len(rs) != identityRefusals {
		t.Fatalf("%s: want the package and the label refused, got:\n%s", s.Kind, refusalsText(rs))
	}
	if !refusalsMention(rs, kManifest, `package is "`+afkPackage+`"`, `the kind wants "`+r15Package+`"`) {
		t.Errorf("%s: the afk package not refused naming both packages:\n%s", s.Kind, refusalsText(rs))
	}
	if !refusalsMention(rs, kManifest, `label is "`+referenceLabel+`"`, `the kind wants "`+echoVRLabel+`"`) {
		t.Errorf("%s: the reference label not refused naming both labels:\n%s", s.Kind, refusalsText(rs))
	}
}

// withRealBadging gives Check, for the APK at path, the text the real aapt2 prints for it (Check reads badging
// through readBadging, which TestMain makes the canned lookup), so the rule runs on aapt2's own output.
func withRealBadging(t *testing.T, path string) string {
	t.Helper()
	badging, err := aapt2Badging(path)
	if err != nil {
		t.Fatal(err)
	}
	setBadging(path, badging)
	return path
}

// checkI13RealAapt2 is checkI13's refusal through the real aapt2, on an APK whose compiled manifest carries the afk
// package: the package refusal names both packages.
func checkI13RealAapt2(t *testing.T, s Spec, entries map[string][]byte) {
	t.Helper()
	requireAapt2(t)
	good := withRealBadging(t, writeManifestAPK(t, r15Package, echoVRLabel, entries))
	if rs := Check(s, good); len(rs) != 0 {
		t.Fatalf("%s: the good APK is refused through aapt2:\n%s", s.Kind, refusalsText(rs))
	}
	afk := withRealBadging(t, writeManifestAPK(t, afkPackage, echoVRLabel, entries))
	r := only(t, Check(s, afk))
	want := `package is "` + afkPackage + `", the kind wants "` + r15Package + `"`
	if r.Entry != kManifest || r.Reason != want {
		t.Errorf("%s: got %s: %q, want %s: %q", s.Kind, r.Entry, r.Reason, kManifest, want)
	}
}

// withoutEntry is entries less name.
func withoutEntry(entries map[string][]byte, name string) map[string][]byte {
	out := map[string][]byte{}
	for k, v := range entries {
		if k != name {
			out[k] = v
		}
	}
	return out
}

// withEntry is entries plus name.
func withEntry(entries map[string][]byte, name string) map[string][]byte {
	out := withoutEntry(entries, name)
	out[name] = []byte(name)
	return out
}
