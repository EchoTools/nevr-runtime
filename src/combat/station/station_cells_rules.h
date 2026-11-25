#pragma once

// The decision of the equipment station's icon grids with LOADOUTS (#600, EchoCombat slice 7 PR 4; he_is_the_cat's
// fix_station_cells.py), in src/combat (S7 of the B19 cutover; ADR 0050 section 10). A copy of the pure functions of
// src/runtime/combat/station_cells.cpp at 6cc9babd6: the old file and its registration keep running until step B, which removes
// them. The functions stand in the namespace nevr_combat::station_cells_rules, not nevr_combat::station_cells, so a program
// never defines one name twice. The game addresses are in station_cells_targets.h; the binding that exposes them, inert, is
// src/runtime/combat/bindings/station_cells.cpp.
//
// For a gear type whose cell count VeilNet publishes, every cell of the grid is positioned (the count is max_icons), and a cell at
// or past the published count is put far off the canvas (kFar; the value is unconfirmed, the canvas size is not in the
// disassembly). The counts are one byte per gear type (0 .. 2) at the RULES mailbox. A type with 0, not published, keeps the
// stock count and the stock position.

#include <cstdint>

namespace nevr_combat::station_cells_rules {

/// The gear types a station grid has: 0 to 2 (one byte of the counts each).
inline constexpr std::int32_t kGearTypes = 3;

/// The far value a cell past its published count is written to, on both axes (unconfirmed; see the header comment above).
inline constexpr float kFar = 100000.0F;

/// The published cell count for `type`, or 0 when it is not published (or the type is not a station gear type).
inline std::uint8_t Published(const volatile std::uint8_t* counts, std::int32_t type) {
  if (counts == nullptr || type < 0 || type >= kGearTypes) return 0;
  return counts[type];
}

/// The loop count: max_icons for a type whose count is published, else the game's own.
inline std::int32_t Count(std::int32_t stock, std::int32_t max_icons, std::int32_t type, const volatile std::uint8_t* counts) {
  return Published(counts, type) != 0 ? max_icons : stock;
}

/// Whether a cell goes off the canvas: its type's count is published and the cell is at or past it.
inline bool OffCanvas(std::int32_t type, std::int32_t cell, const volatile std::uint8_t* counts) {
  const std::uint8_t n = Published(counts, type);
  return n != 0 && cell >= n;
}

}  // namespace nevr_combat::station_cells_rules
