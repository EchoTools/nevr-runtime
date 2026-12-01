#pragma once

// The scenario's pass edge (#2876, the B1 tac-mod scenario spec items 2 and 7), for the control endpoint's pass_mark
// (runtime/scenario/scenario_control.cpp). veilnet.cpp defines it: it reads the four use counters, the skip counter and the selected
// tac mod from the EC page; the record is combat/pass_records.h's. PC only: the Quest has no scenario pass mark.

namespace nevr_combat::pass_edge {

/// A pass edge. On `start` the counters are kept; on the end of an open pass one `selected: <name>` line and one
/// `pass records: uses V=<n> P=<n> T=<n> O=<n> skipped=<n>` line are written (Info, module=veilnet). Once per pass, from the
/// control thread; nothing per frame. Returns whether the edge was taken: false when VeilNet is not started (the veil group is
/// off), and on an end with no open pass (one Warning says so).
bool PassEdge(bool start);

}  // namespace nevr_combat::pass_edge
