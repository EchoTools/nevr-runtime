// PC binding of the equipment station's icon grids with LOADOUTS (#600, EchoCombat slice 7 PR 4; he_is_the_cat's fix_station_cells.py,
// read as text, reconstructed here as two hooks on the station's script, mp_combat_equip_podium_logic e0fdfda9a944e8ff). ADR 0050
// section 10. The decision is src/combat/station/station_cells_rules.h and the game addresses and bytes are
// src/combat/station/station_cells_targets.h; this file holds what only the PC edge does: the two detours and their trampolines,
// the registration with the script hook table and the log line.
//
// The script lays out one grid per gear type: for cells 0 .. count - 1 it sets the icon up and positions it (Cat's reading of the loop
// in setupicons; the loop node is not in the stock disassembly, so it does not confirm it). The count is expression d45bb367, RVA 0x16710
// (the stock disassembly's function at 0x180016710): min(total + locks to show, max_icons), max_icons being the int at +0xB0 of the
// script's data (confirmed in the full stock disassembly, llvm-objdump of the shipped DLL: 0x180016839 reads it, 0x18001683F is the min;
// the shipped bytes match). Cells past it are never touched. In the stock game a column never shrinks (Cat claims this; unconfirmed
// here). When the tac mod list a station shows changes while the match runs, the cells a longer layout used stay where they were and show
// over the new one. So, for a gear type whose cell count is published (station_cells_rules.h CellCounts):
//  - the count is max_icons, so every cell is positioned;
//  - the position of a cell (expression 34396d3 newposition, RVA 0x1D130 = the stock disassembly's function at 0x18001D130: it writes
//    the cell's Vec2 to its first argument, confirmed) at or past the published count is put far off the canvas (the far value is
//    unconfirmed: the canvas size is not in the disassembly).
// The thread data both read is ctx[0x19] (confirmed: `movq 0xc8(%rcx)` at 0x180016754 in the count, `movq 0xc8(%rdx)` at 0x18001D16B in
// newposition). +0x00 is the value the count reads as the gear type (0x180016776; the name "type" is Cat's). +0x04 is the cell index: Cat
// claims it and it is NOT confirmed. newposition reads neither +0 nor +4 (it reads +0x48, +0x58 and +0x5c). The only write to +0x04 the
// listing shows is the node op at 0x18000B4A1 (`movl $0x0, 0x4(%rax)` after `movq 0xc8(%rcx), %rax`), which fits a loop counter and
// does not prove it. Debt B008-station-cells-1: cleared only by a live run in which a column that shrinks leaves no icon of the
// longer layout behind. The row-to-type mapping and the lock term are unconfirmed: the stock disassembly never reads the
// counts. Decision (unmeasured): a type with 0, not published, keeps the stock count, so its layout is the stock one. Cat's tool differs:
// his LOOP_MIN change sets every grid to max_icons whatever was published (his source, read as text; it is not in this tree, so this is
// not re-checked here; the visible effect is not measured).
//
// The counts are the component's own (station_cells_rules.h GameCellCounts), written by whoever owns the tac mod list a station shows
// (today veilnet.cpp StationView, which publishes items + 1 for the lock) and read here. They no longer live in the RULES mailbox.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/station/station_cells_rules.h"
#include "combat/station/station_cells_targets.h"
#include "core/logging.h"
#include "runtime/combat/bindings/station_cells_entry.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_station_cells {

namespace rules = nevr_combat::station_cells_rules;
namespace targets = nevr_combat::station_cells_targets;

using CountFn = std::int32_t (*)(std::int64_t* ctx);
using PositionFn = std::uint64_t* (*)(std::uint64_t* out, std::int64_t* ctx);

// The rows' original functions: set by the script hook table when it installs the rows, called by the detours.
CountFn g_count = nullptr;
PositionFn g_position = nullptr;
std::atomic_bool g_registered{false};

// The thread data's gear type (+0) and cell (+4).
const std::int32_t* ThreadData(std::int64_t* ctx) {
  std::int32_t* data = nullptr;
  std::memcpy(&data, reinterpret_cast<std::uint8_t*>(ctx) + targets::kThreadDataOffset, sizeof data);
  return data;
}

std::int32_t CountHook(std::int64_t* ctx) {
  const std::int32_t stock = g_count(ctx);
  const std::int32_t* thread = ThreadData(ctx);
  if (thread == nullptr) return stock;
  const auto* data = *reinterpret_cast<const std::uint8_t* const*>(reinterpret_cast<const std::uint8_t*>(ctx[0]) +
                                                                   targets::kScriptDataOffset);
  std::int32_t max_icons = 0;
  std::memcpy(&max_icons, data + targets::kMaxIconsOffset, sizeof max_icons);
  return rules::Count(stock, max_icons, thread[0], rules::GameCellCounts().Data());
}

std::uint64_t* PositionHook(std::uint64_t* out, std::int64_t* ctx) {
  std::uint64_t* const r = g_position(out, ctx);
  const std::int32_t* thread = ThreadData(ctx);
  if (thread != nullptr && rules::OffCanvas(thread[0], thread[1], rules::GameCellCounts().Data())) {
    const float off_canvas[2] = {rules::kFar, rules::kFar};
    std::memcpy(out, off_canvas, sizeof off_canvas);
  }
  return r;
}

// The rows Register installs.
inline constexpr std::size_t kRowCount = 2;

void Register() {
  if (g_registered.exchange(true)) return;
  const nevr_script_hooks::Hook rows[kRowCount] = {
      {targets::kScript, targets::kCountRva, targets::kCountPrologue, sizeof targets::kCountPrologue,
       reinterpret_cast<void*>(&CountHook), reinterpret_cast<void**>(&g_count), "station cells: every cell of a published grid"},
      {targets::kScript, targets::kPositionRva, targets::kPositionPrologue, sizeof targets::kPositionPrologue,
       reinterpret_cast<void*>(&PositionHook), reinterpret_cast<void**>(&g_position),
       "station cells: cells past the published count off the canvas"},
  };
  nevr_script_hooks::Register(rows, kRowCount);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] station cells fix registered script=%016llx hooks=%zu (a column of tac mods that shrinks leaves no icon of the "
      "longer layout behind; installed when the equipment station's script loads)",
      static_cast<unsigned long long>(targets::kScript), kRowCount);
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() {
  g_registered = false;
  rules::GameCellCounts().Reset();
}
#endif

}  // namespace nevr_combat::binding_station_cells
