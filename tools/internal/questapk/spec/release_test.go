package spec

import "testing"

// releaseBuild is a good release APK: every shipped entry, the empty stamp and a shim with no observe mark.
func releaseBuild() map[string][]byte { return shippedBuild("", []byte(kindPlainShim)) }

func TestReleaseIsThePlainBuildOnThePinnedBase(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "release")
	if s.Kind != "release" || s.Stamp != "" || s.Input {
		t.Errorf("release: kind %q stamp %q input %v, want release, the empty word, shipped", s.Kind, s.Stamp, s.Input)
	}
	if len(s.Libs) != 0 {
		t.Errorf("release: libs %v, want none (the combat modules are the sentinel's own)", s.Libs)
	}
	checkCommonShape(t, s)
}

func TestReleasePassesAGoodRelease(t *testing.T) {
	t.Parallel()
	if rs := Check(mustGet(t, "release"), writeProductAPK(t, releaseBuild())); len(rs) != 0 {
		t.Fatalf("a good release refused:\n%s", refusalsText(rs))
	}
}

// Each entry a release must hold is refused by name when it is missing, and is the only refusal.
func TestReleaseRefusesEachMissingEntry(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "release")
	for _, name := range shippedMustHold {
		r := only(t, Check(s, writeProductAPK(t, withoutEntry(releaseBuild(), name))))
		if r.Entry != name || r.Reason != "missing from the APK; the kind must hold it" {
			t.Errorf("missing %s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// The deleted plugin's library (it turned the combat area on) and the plugin manifest (no release APK carries a
// plugin) are refused by name.
func TestReleaseRefusesTheDeletedPluginAndAPluginManifest(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "release")
	for _, name := range []string{kDeletedPlugin, kPluginManifest} {
		r := only(t, Check(s, writeProductAPK(t, withEntry(releaseBuild(), name))))
		if r.Entry != name || r.Reason != "present; the kind must not hold it" {
			t.Errorf("%s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// A stamped build is not the plain release: the refusal quotes the word found and the empty word.
func TestReleaseRefusesAVariantStamp(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "release")
	for _, word := range []string{"combat", "arena", kDeletedWord} {
		r := only(t, Check(s, writeProductAPK(t, shippedBuild(word, []byte(kindPlainShim)))))
		if r.Entry != kStamp || !refusalsMention([]Refusal{r}, `"`+word+`"`, `wants ""`) {
			t.Errorf("stamp %s: got %s: %s", word, r.Entry, r.Reason)
		}
	}
}

// I1's class: a store base is refused, naming the pin and both sha256s.
func TestReleaseBaseMustBeThePinnedReferenceI1(t *testing.T) {
	t.Parallel()
	checkBaseRefusesAStore(t, mustGet(t, "release"))
}

// I13: a release whose manifest carries the pinned base's package and label (the rename skipped) is refused, quoting
// both packages and both labels.
func TestReleaseRefusesTheAfkPackageI13(t *testing.T) {
	t.Parallel()
	checkI13(t, mustGet(t, "release"), releaseBuild())
}

// I13 through the real aapt2: a fixture APK with a compiled manifest whose package is afk is refused, naming both.
func TestReleaseRefusesTheAfkPackageThroughAapt2I13(t *testing.T) {
	t.Parallel()
	checkI13RealAapt2(t, mustGet(t, "release"), releaseBuild())
}
