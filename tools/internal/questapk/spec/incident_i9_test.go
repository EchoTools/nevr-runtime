package spec

import "testing"

// stampAndMarkRefusals is the count of the observe build's stamp refusal and mark refusal on a kind that is not observe.
const stampAndMarkRefusals = 2

// I9 (the observe APK dev.381, "it has no bullet effects"), as the facts of the incident: it carried the observe stamp
// (the sentinel logged `combat_active active=0 reason=not_a_combat_variant variant=observe`), its shim carried the
// observe mark, and it held every entry of a repacked build. It is an observe build, so the observe kind passes it; the
// kinds that promise something else refuse it naming the stamp it has, the one they want, and the mark: release (the
// empty word) and profiling (combat), so the observe build cannot pass as either. It held no redirect library, which
// profiling refuses too (I3's class); release wants none.
func TestIncidentI9ObserveBuildPassesOnlyAsObserve(t *testing.T) {
	t.Parallel()
	dev381 := shippedBuild("observe", kindMarkedShim())
	if rs := Check(mustGet(t, "observe"), writeProductAPK(t, dev381)); len(rs) != 0 {
		t.Fatalf("observe refuses the dev.381 facts, which it describes:\n%s", refusalsText(rs))
	}
	for _, c := range []struct{ kind, word string }{{"release", ""}, {"profiling", "combat"}} {
		s := mustGet(t, c.kind)
		rs := Check(s, writeProductAPK(t, dev381))
		if want := stampAndMarkRefusals + len(s.Libs); len(rs) != want {
			t.Fatalf("%s: want the stamp, the mark and %d libraries refused, got:\n%s", c.kind, len(s.Libs),
				refusalsText(rs))
		}
		for _, lib := range s.Libs {
			if !refusalsMention(rs, lib, "required library missing") {
				t.Errorf("%s: the missing library %s not refused:\n%s", c.kind, lib, refusalsText(rs))
			}
		}
		if !refusalsMention(rs, kStamp, `stamp is "observe", the kind wants "`+c.word+`"`) {
			t.Errorf("%s: the observe stamp not refused by name:\n%s", c.kind, refusalsText(rs))
		}
		if !refusalsMention(rs, kShim, "carries the observe mark") {
			t.Errorf("%s: the observe mark not refused:\n%s", c.kind, refusalsText(rs))
		}
	}
}
