package combatwiring

import "testing"

// The declined markers' lines and their flush (#2348): the heal route counts a declined marker, and two sinks write its lines and the count
// the last line did not cover. combat.cpp sets the sinks in overcharge_cutover::Start and flushes in overcharge_cutover::OnFrame. The former
// powerboost.cpp flushed from the heal bubble update, and when that file went the flush had no caller; the sinks were never set at all. Each line
// is compared whole, so a deleted line or a changed gate fails.
func TestTheDeclinedMarkerSinksAreSetInStartAndFlushedInOnFrame(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	for _, line := range []string{
		"nevr_combat::binding_heal_server::SetDeclinedSinks(&ReportDeclined, &ReportDeclinedFlushed);",
		"g_declinedSinks = true;",
		"if (g_declinedSinks) nevr_combat::binding_heal_server::FlushDeclinedMarkers();",
	} {
		if n := exactLineCount(src, line); n != 1 {
			t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
		}
	}
	if n := exactLineCount(src, "nevr_combat::binding_heal_server::FlushDeclinedMarkers();"); n != 0 {
		t.Errorf("combat.cpp calls nevr_combat::binding_heal_server::FlushDeclinedMarkers(); ungated (%d lines), want it only under g_declinedSinks", n)
	}
}
