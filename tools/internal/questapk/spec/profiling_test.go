package spec

import (
	"fmt"
	"testing"
)

// withRedirects is entries plus the redirect libraries the combat area registers (combat_test.go's questRedirectNames,
// read from the C++ sources).
func withRedirects(t *testing.T, entries map[string][]byte) map[string][]byte {
	t.Helper()
	for _, name := range questRedirectNames(t) {
		entries[name] = []byte(name)
	}
	return entries
}

// profilingBuild is a good profiling APK: every shipped entry, the redirect libraries, the combat stamp and a shim with
// no observe mark.
func profilingBuild(t *testing.T) map[string][]byte {
	t.Helper()
	return withRedirects(t, shippedBuild("combat", []byte(kindPlainShim)))
}

func TestProfilingIsTheCombatWordOnThePinnedBase(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "profiling")
	if s.Kind != "profiling" || s.Stamp != "combat" || s.Input {
		t.Errorf("profiling: kind %q stamp %q input %v, want profiling, combat, shipped", s.Kind, s.Stamp, s.Input)
	}
	checkCommonShape(t, s)
}

func TestProfilingPassesAGoodBuild(t *testing.T) {
	t.Parallel()
	if rs := Check(mustGet(t, "profiling"), writeProductAPK(t, profilingBuild(t))); len(rs) != 0 {
		t.Fatalf("a good profiling build refused:\n%s", refusalsText(rs))
	}
}

// Each entry a profiling build must hold is refused by name when it is missing, and is the only refusal.
func TestProfilingRefusesEachMissingEntry(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "profiling")
	for _, name := range shippedMustHold {
		r := only(t, Check(s, writeProductAPK(t, withoutEntry(profilingBuild(t), name))))
		if r.Entry != name || r.Reason != "missing from the APK; the kind must hold it" {
			t.Errorf("missing %s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

func TestProfilingRefusesTheDeletedPluginAndAPluginManifest(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "profiling")
	for _, name := range []string{kDeletedPlugin, kPluginManifest} {
		r := only(t, Check(s, writeProductAPK(t, withEntry(profilingBuild(t), name))))
		if r.Entry != name || r.Reason != "present; the kind must not hold it" {
			t.Errorf("%s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

// A word that does not run combat (the deleted plugin's word included) is refused, quoting both words.
func TestProfilingRefusesAnotherWord(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "profiling")
	for _, word := range []string{"arena", kDeletedWord, "perf-probe"} {
		r := only(t, Check(s, writeProductAPK(t, withRedirects(t, shippedBuild(word, []byte(kindPlainShim))))))
		if r.Entry != kStamp || !refusalsMention([]Refusal{r}, `stamp is "`+word+`"`, `wants "combat"`) {
			t.Errorf("stamp %q: got %s: %s", word, r.Entry, r.Reason)
		}
	}
}

func TestProfilingBaseMustBeThePinnedReferenceI1(t *testing.T) {
	t.Parallel()
	checkBaseRefusesAStore(t, mustGet(t, "profiling"))
}

func TestProfilingRefusesTheAfkPackageI13(t *testing.T) {
	t.Parallel()
	checkI13(t, mustGet(t, "profiling"), profilingBuild(t))
}

func TestProfilingRefusesTheAfkPackageThroughAapt2I13(t *testing.T) {
	t.Parallel()
	checkI13RealAapt2(t, mustGet(t, "profiling"), profilingBuild(t))
}

// The profiling kind's libraries are the ones the combat area registers, and each one missing is refused by name (I3 and
// I11: a combat stamp without its redirect libraries).
func TestProfilingRefusesEachMissingRedirectLibraryI3(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "profiling")
	want := questRedirectNames(t)
	if len(want) == 0 || fmt.Sprint(s.Libs) != fmt.Sprint(want) {
		t.Fatalf("profiling libs %v, the combat area registers %v", s.Libs, want)
	}
	for _, name := range want {
		r := only(t, Check(s, writeProductAPK(t, withoutEntry(profilingBuild(t), name))))
		if r.Entry != name || r.Reason != "required library missing from the APK" {
			t.Errorf("missing %s: got %s: %s", name, r.Entry, r.Reason)
		}
	}
}
