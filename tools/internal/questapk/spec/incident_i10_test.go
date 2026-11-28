package spec

import "testing"

// I10 (dev.380, the profiling APK), as the facts of the incident: the dev script passed eleven empty arguments to the
// repack, so the variant word was empty, the sentinel logged `combat_active active=0 reason=not_a_combat_variant
// variant=none variant_source=stamp`, and no combat module installed. Its stamp entry was empty and its shim unmarked;
// the fixture carries the redirect libraries, so the stamp is the one fact refused.
// The profiling kind refuses it, once, naming the stamp it has and the one it wants.
func TestIncidentI10EmptyWordRefusedByProfiling(t *testing.T) {
	t.Parallel()
	dev380 := withRedirects(t, shippedBuild("", []byte(kindPlainShim)))
	r := only(t, Check(mustGet(t, "profiling"), writeProductAPK(t, dev380)))
	if want := `stamp is "", the kind wants "combat"`; r.Entry != kStamp || r.Reason != want {
		t.Errorf("got %s: %q, want %s: %q", r.Entry, r.Reason, kStamp, want)
	}
}
