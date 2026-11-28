package spec

import (
	"errors"
	"testing"
)

// referenceMustHold is what the renamed reference base must hold, written out.
var referenceMustHold = []string{kManifest, kSwitchList, kAssetPatch, kVrApi, kLibR15, kShim}

// referenceBuild is a good renamed base: the entries above and nothing the repack stages.
func referenceBuild() map[string][]byte {
	entries := map[string][]byte{}
	for _, name := range referenceMustHold {
		entries[name] = []byte(name)
	}
	return entries
}

func TestReferenceIsThePinnedBaseAsAnInput(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "reference")
	if s.Kind != "reference" || s.Stamp != "" || !s.Input || len(s.Libs) != 0 {
		t.Errorf("reference: kind %q stamp %q input %v libs %v, want reference, no word, an input, no libs", s.Kind,
			s.Stamp, s.Input, s.Libs)
	}
	checkCommonShape(t, s)
}

func TestReferencePassesTheRenamedBase(t *testing.T) {
	t.Parallel()
	if rs := Check(mustGet(t, "reference"), writeProductAPK(t, referenceBuild())); len(rs) != 0 {
		t.Fatalf("the renamed base refused:\n%s", refusalsText(rs))
	}
}

func TestReferenceRefusesEachMissingEntry(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "reference")
	for _, name := range referenceMustHold {
		r := only(t, Check(s, writeProductAPK(t, withoutEntry(referenceBuild(), name))))
		if r.Entry != name || r.Reason != "missing from the APK; the kind must hold it" {
			t.Errorf("missing %s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// A base holding anything the repack stages, the deleted plugin's library or a plugin manifest was repacked before:
// each is refused by name.
func TestReferenceRefusesARepackedBase(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "reference")
	for _, name := range []string{kRuntime, kStamp, kOrigLoader, kDeletedPlugin, kPluginManifest} {
		r := only(t, Check(s, writeProductAPK(t, withEntry(referenceBuild(), name))))
		if r.Entry != name || r.Reason != "present; the kind must not hold it" {
			t.Errorf("%s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

func TestReferenceBaseMustBeThePinnedReferenceI1(t *testing.T) {
	t.Parallel()
	checkBaseRefusesAStore(t, mustGet(t, "reference"))
}

// The reference kind is an input: the package and label rules are skipped for it (spec.go, Spec.Input), so the base
// before its rename (the pinned base's package and label) passes, and a badging that cannot be read is not even
// needed. I13 is refused on each shipped kind's signed APK instead.
func TestReferenceSkipsThePackageAndLabelRules(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "reference")
	if rs := Check(s, writeKindAPK(t, referenceBuild(), afkPackage, referenceLabel)); len(rs) != 0 {
		t.Errorf("the unrenamed base refused on its identity:\n%s", refusalsText(rs))
	}
	path := writeAPK(t, referenceBuild())
	setBadgingError(path, errors.New(badgingErrText))
	if rs := Check(s, path); len(rs) != 0 {
		t.Errorf("an input whose badging cannot be read refused:\n%s", refusalsText(rs))
	}
}
