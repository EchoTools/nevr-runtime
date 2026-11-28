package spec

import "testing"

// observeBuild is a good observe APK: every shipped entry, the observe stamp and a shim with the observe mark.
func observeBuild() map[string][]byte { return shippedBuild("observe", kindMarkedShim()) }

func TestObserveIsTheObserveWordOnThePinnedBase(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "observe")
	if s.Kind != "observe" || s.Stamp != "observe" || s.Input {
		t.Errorf("observe: kind %q stamp %q input %v, want observe, observe, shipped", s.Kind, s.Stamp, s.Input)
	}
	if len(s.Libs) != 0 {
		t.Errorf("observe: libs %v, want none (an observe build runs no combat)", s.Libs)
	}
	checkCommonShape(t, s)
}

func TestObservePassesAGoodBuild(t *testing.T) {
	t.Parallel()
	if rs := Check(mustGet(t, "observe"), writeProductAPK(t, observeBuild())); len(rs) != 0 {
		t.Fatalf("a good observe build refused:\n%s", refusalsText(rs))
	}
}

// Each entry an observe build must hold is refused by name when it is missing, and is the only refusal.
func TestObserveRefusesEachMissingEntry(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "observe")
	for _, name := range shippedMustHold {
		if name == kShim {
			continue // an absent shim holds no mark: TestObserveRefusesAShimWithoutTheMark covers it
		}
		r := only(t, Check(s, writeProductAPK(t, withoutEntry(observeBuild(), name))))
		if r.Entry != name || r.Reason != "missing from the APK; the kind must hold it" {
			t.Errorf("missing %s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
	got := Check(s, writeProductAPK(t, withoutEntry(observeBuild(), kShim)))
	if !refusalsMention(got, kShim, "missing from the APK") {
		t.Errorf("missing shim not refused by name:\n%s", refusalsText(got))
	}
}

// The deleted plugin's library and a plugin manifest are refused by name: an observe build runs no combat and
// packages no plugin.
func TestObserveRefusesTheDeletedPluginAndAPluginManifest(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "observe")
	for _, name := range []string{kDeletedPlugin, kPluginManifest} {
		r := only(t, Check(s, writeProductAPK(t, withEntry(observeBuild(), name))))
		if r.Entry != name || r.Reason != "present; the kind must not hold it" {
			t.Errorf("%s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// I9's class: another kind's word on an observe build is refused, quoting both words.
func TestObserveRefusesAnotherWordI9(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "observe")
	for _, word := range []string{"", "combat", "arena"} {
		r := only(t, Check(s, writeProductAPK(t, shippedBuild(word, kindMarkedShim()))))
		if r.Entry != kStamp || !refusalsMention([]Refusal{r}, `stamp is "`+word+`"`, `wants "observe"`) {
			t.Errorf("stamp %q: got %s: %s", word, r.Entry, r.Reason)
		}
	}
}

// An observe stamp on a shim without the mark (no shim, a plain shim, or the mark's text without its NUL bounds) is
// refused: a build that names itself observe with no observe code.
func TestObserveRefusesAShimWithoutTheMark(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "observe")
	for name, shim := range map[string][]byte{
		"plain":     []byte(kindPlainShim),
		"unbounded": []byte("\x7fELF\x00nevr_observe_buildX\x00"),
	} {
		r := only(t, Check(s, writeProductAPK(t, shippedBuild("observe", shim))))
		if r.Entry != kShim || r.Reason != "the observe kind's shim has no observe mark" {
			t.Errorf("%s shim: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// A build with no stamp entry is refused by name.
func TestObserveRefusesAMissingStamp(t *testing.T) {
	t.Parallel()
	r := only(t, Check(mustGet(t, "observe"), writeProductAPK(t, withoutEntry(observeBuild(), kStamp))))
	if r.Entry != kStamp || !refusalsMention([]Refusal{r}, "stamp entry missing", `"observe"`) {
		t.Errorf("got %s: %s", r.Entry, r.Reason)
	}
}

// I1's class: a store or composed base is refused, naming the pin and both sha256s.
func TestObserveBaseMustBeThePinnedReferenceI1(t *testing.T) {
	t.Parallel()
	checkBaseRefusesAStore(t, mustGet(t, "observe"))
}

// I13: an observe build with the pinned base's package and label is refused, quoting both.
func TestObserveRefusesTheAfkPackageI13(t *testing.T) {
	t.Parallel()
	checkI13(t, mustGet(t, "observe"), observeBuild())
}

// I13 through the real aapt2.
func TestObserveRefusesTheAfkPackageThroughAapt2I13(t *testing.T) {
	t.Parallel()
	checkI13RealAapt2(t, mustGet(t, "observe"), observeBuild())
}
