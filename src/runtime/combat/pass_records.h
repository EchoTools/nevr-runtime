#pragma once
// The per-pass records of the B1 tac-mod scenario (#2876, the B1 tac-mod scenario spec, items 2 and 7). A pass is the window
// between the scenario's `pass start n=<k>` and `pass end n=<k>` marks (runtime/scenario/scenario_control.cpp, kPassMark). At the start
// the edge reads the four local use counters and the skip counter; at the end it reads them again and the selected tac mod, and writes
// exactly one `selected: <name>` line and one `pass records: ...` line. The counts are differences of the game's counters, never a
// count of log lines, so a line the log cap drops (veilnet.cpp, kInfoCap) cannot change them.
//
// The counters are the ones Tick's use watcher reads (runtime/patch/ec_rules.h, WatchUses, in "VPTO" order: veil, point, teleport,
// overcharge) and the skip counter of the equip cell (runtime/combat/equip_cell.h, +10). Each is a u32 that only rises, so a pass's
// count is end minus start in unsigned arithmetic, which stays right across a wrap.
//
// Pure: no Windows header, no game read. The PC glue is veilnet.cpp's PassEdge (runtime/combat/pass_edge.h). PC only: the Quest has no
// scenario pass mark, so nothing on the Quest calls this.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nevr_combat::pass_records {

/// The use counters' count and their letters, in WatchUses's order.
inline constexpr std::size_t kUseTypes = 4;
inline constexpr std::array<char, kUseTypes> kUseLetters = {'V', 'P', 'T', 'O'};

/// What the edge reads from the game at one pass edge.
struct Counters {
  std::array<std::uint32_t, kUseTypes> uses{};  // the four use counters, "VPTO"
  std::uint32_t skips = 0;                      // the equip cell's skip counter
  std::uint64_t selected = 0;                   // the selected tac mod's symbol (the EC page's kEquipSel)
};

/// One pass's record.
struct Record {
  std::array<std::uint32_t, kUseTypes> uses{};  // uses of each type within the pass
  std::uint32_t skipped = 0;                    // skips within the pass
  std::uint64_t selected = 0;                   // the selection at the pass end
};

/// The record of the pass from `start` to `end`: each count is end minus start (unsigned, so a wrap is counted right), and the
/// selection is the one at the end.
inline Record Between(const Counters& start, const Counters& end) {
  Record r;
  for (std::size_t k = 0; k < kUseTypes; ++k) r.uses[k] = end.uses[k] - start.uses[k];
  r.skipped = end.skips - start.skips;
  r.selected = end.selected;
  return r;
}

/// The selection line: "selected: <name>", the form the spec's `selected` query reads.
inline std::string SelectedText(std::string_view name) {
  std::string s = "selected: ";
  s.append(name.data(), name.size());
  return s;
}

/// The counts line: "pass records: uses V=<n> P=<n> T=<n> O=<n> skipped=<n>".
inline std::string CountsText(const Record& r) {
  std::string s = "pass records: uses";
  for (std::size_t k = 0; k < kUseTypes; ++k) {
    s += ' ';
    s += kUseLetters[k];
    s += '=';
    s += std::to_string(r.uses[k]);
  }
  s += " skipped=" + std::to_string(r.skipped);
  return s;
}

/// The pass between two edges. Start keeps the counters (a second Start begins the pass again); End gives the record and closes the
/// pass, or nothing when no pass is open (an end with no start writes no record).
class Pass {
 public:
  void Start(const Counters& at) {
    start_ = at;
    open_ = true;
  }
  std::optional<Record> End(const Counters& at) {
    if (!open_) return std::nullopt;
    open_ = false;
    return Between(start_, at);
  }
  bool Open() const { return open_; }

 private:
  Counters start_{};
  bool open_ = false;
};

}  // namespace nevr_combat::pass_records
