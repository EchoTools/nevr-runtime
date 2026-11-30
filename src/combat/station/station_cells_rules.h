#pragma once

// The decision of the equipment station's icon grids with a shrinking tac mod list (#600, EchoCombat slice 7 PR 4; he_is_the_cat's
// fix_station_cells.py), in src/combat (S7 of the B19 cutover; ADR 0050 section 10). The game addresses are in station_cells_targets.h;
// the PC binding that hooks the station's script and calls these is src/runtime/combat/bindings/station_cells.cpp.
//
// For a gear type whose cell count is published, every cell of the grid is positioned (the count is max_icons), and a cell at or past the
// published count is put far off the canvas (kFar; the value is unconfirmed, the canvas size is not in the disassembly). The counts are one
// byte per gear type (0 .. 2), the component's own CellCounts. A type with 0, not published, keeps the stock count and the stock position.

#include <cstdint>

namespace nevr_combat::station_cells_rules {

/// The gear types a station grid has: 0 to 2 (one byte of the counts each).
inline constexpr std::int32_t kGearTypes = 3;

/// The cell counts the station's script hooks read: one byte per gear type, 0 = not published. The owner of the tac mod list a station
/// shows publishes `items + 1` (the lock) for each type with Set; the hooks read them through Data(). VeilNet published them in the RULES
/// mailbox before; the counts are the component's own now, so the mailbox is no part of the station's cells. They are assumed written and
/// read on the game's thread (the tac mod list's hook and the station script's hooks), so plain volatile bytes carry them, as the mailbox
/// did; the assumption is not established from the binary (the debt row of the cutover commit names it).
class CellCounts {
 public:
  /// Publishes `count` cells for gear type `type`. A type that is not a station gear type is ignored.
  void Set(std::int32_t type, std::uint8_t count) {
    if (type >= 0 && type < kGearTypes) counts_[type] = count;
  }
  /// The count published for `type`, 0 when none (or not a station gear type).
  std::uint8_t Get(std::int32_t type) const { return type >= 0 && type < kGearTypes ? counts_[type] : std::uint8_t{0}; }
  /// The bytes the decision functions below read.
  const volatile std::uint8_t* Data() const { return counts_; }
  /// Forgets every published count: no type is published.
  void Reset() {
    for (volatile std::uint8_t& c : counts_) c = 0;
  }

 private:
  volatile std::uint8_t counts_[kGearTypes] = {};
};

/// The one set of counts of this process.
inline CellCounts& GameCellCounts() {
  static CellCounts counts;
  return counts;
}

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
