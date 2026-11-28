package spec

import "testing"

// I1 (Quest APKs v6.16.0 to v6.16.3, #1994), as the facts tools/quest_release_base.py records: the release was repacked
// from the store APK, which holds the game's manifest, libvrapi.so, libr15.so and its loader but none of the reference
// build's entries, assets/afk_default_on.txt and libassetpatch.so (REFERENCE_ENTRIES). The reference kind refuses that
// base on its entries, naming exactly the two it lacks, and CheckBase refuses the file, naming the pin.
func TestIncidentI1StoreAPKRefusedByReference(t *testing.T) {
	t.Parallel()
	s := mustGet(t, "reference")
	store := withoutEntry(withoutEntry(referenceBuild(), kSwitchList), kAssetPatch)
	got := Check(s, writeProductAPK(t, store))
	want := []string{kSwitchList, kAssetPatch}
	if len(got) != len(want) {
		t.Fatalf("want %d refusals, got:\n%s", len(want), refusalsText(got))
	}
	for i, name := range want {
		if got[i].Entry != name || got[i].Reason != "missing from the APK; the kind must hold it" {
			t.Errorf("refusal %d: got %s: %s, want %s missing", i, got[i].Entry, got[i].Reason, name)
		}
	}
	checkBaseRefusesAStore(t, s)
}
