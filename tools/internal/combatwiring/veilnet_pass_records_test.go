package combatwiring

import (
	"strings"
	"testing"
)

const scenarioControl = "src/runtime/scenario/scenario_control.cpp"

// #2875 (B1 tac-mod scenario, items 2 and 7): the spec's `selected:` record is written once per pass, at the pass end, by
// PassEdge. Tick's line for a change of the selection must use another text, or a pass with a change reads as two records.
func TestTickWritesNoSelectedRecordOnAChange(t *testing.T) {
	tick := body(t, code(t, veilnet), "DWORD WINAPI Tick(LPVOID) {")
	if strings.Contains(tick, `Log("selected: `) {
		t.Errorf("Tick writes the pass record's \"selected:\" form when the selection changes; it must write \"tac mod picked:\"")
	}
	if !strings.Contains(tick, `if (selected) Log("tac mod picked: %s", TacMod((uint64_t)selected));`) {
		t.Errorf("Tick does not write the change of the selection as \"tac mod picked: <name>\"")
	}
}

// PassEdge reads the counters at each edge and writes the two lines from pass_records.h: the counts are the counters'
// differences, never a count of log lines (item 7).
func TestPassEdgeWritesTheRecordsFromTheCounters(t *testing.T) {
	src := code(t, veilnet)
	counters := body(t, src, "static nevr_combat::pass_records::Counters PassCounters() {")
	for _, want := range []string{
		"c.uses[k] = ecr::Load32(g_page + ecr::UseOf(static_cast<int>(k)));",
		"c.skips = ecr::Load32(g_base + EQUIP_RVA + nevr_combat::kEquipSkipsOffset);",
		"c.selected = ecr::Load64(g_page + ecr::kEquipSel);",
	} {
		if !strings.Contains(counters, want) {
			t.Errorf("PassCounters does not read %s", want)
		}
	}
	edge := body(t, src, "bool PassEdge(bool start) {")
	for _, want := range []string{
		"if (!g_hooked) return false;",
		"if (start) g_pass.Start(now);",
		"else record = g_pass.End(now);",
		`Log("%s", nevr_combat::pass_records::SelectedText(TacMod(record->selected)).c_str());`,
		`Log("%s", nevr_combat::pass_records::CountsText(*record).c_str());`,
	} {
		if !strings.Contains(edge, want) {
			t.Errorf("PassEdge does not %s", want)
		}
	}
	if sel, counts := strings.Index(edge, "SelectedText("), strings.Index(edge, "CountsText("); sel < 0 || counts < sel {
		t.Errorf("PassEdge must write the selected line before the counts line")
	}
}

// The control endpoint's pass_mark hands the edge to PassEdge before it writes its marker, so the records of a pass end fall
// inside the pass's window (`pass start n=<k>` to `pass end n=<k>`), and its reply names the edge as taken or not.
func TestThePassMarkCallsThePassEdgeBeforeItsMarker(t *testing.T) {
	src := code(t, scenarioControl)
	at := strings.Index(src, "case nevr_scenario_protocol::Op::kPassMark: {")
	if at < 0 {
		t.Fatal("no kPassMark case")
	}
	c := body(t, src[at:], "case nevr_scenario_protocol::Op::kPassMark: {")
	marker := strings.Index(c, `Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] %s", text.c_str());`)
	edge := strings.Index(c, `nevr_combat::veilnet::PassEdge(cmd.passEdge == "start")`)
	if marker < 0 || edge < 0 || edge > marker {
		t.Errorf("the kPassMark case does not call PassEdge before it writes its marker: %s", c)
	}
	if !strings.Contains(c, `{"pass_edge", edgeTaken}`) {
		t.Errorf("the kPassMark reply does not name PassEdge's result as \"pass_edge\": %s", c)
	}
}
