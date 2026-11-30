// local_equip_read.h: the local player's tac mod as the game's own record holds it, and the line that says so (#2875, U5).
// Header-only and pure (no game call, no log), so a GTest drives it with fake memory (tests/test_scenario_pass_mark.cpp).
//
// The layout is the one runtime/combat/tac_pick.cpp reads for this machine: the component's index table at +0xC8 (4 bytes per
// sparse index: u16 dense index, u16 generation), its records at +0xF8 (0x58 bytes each), and the tac mod's value at +0x20 of a
// record (equipment_refire_rules.h kRecordValueOffset[1]). A local index of FFFFh means no local player.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "runtime/combat/local_equip.h"
#include "runtime/patch/equipment_refire_rules.h"

namespace nevr_scenario_local_equip {

/// LocalEntry: the index table entry for index i is at table + i * 4.
inline constexpr std::size_t kIndexEntryStride = 4;

/// The tac mod value the local player's record holds, read from component at local index. Read is read(address, out, size),
/// true when every byte was read. False with why (no local record, a table or record that is absent or unreadable).
template <typename Read>
bool LocalTacMod(Read read, std::uint64_t component, std::uint32_t index, std::uint64_t* tac, std::string* why) {
  namespace er = nevr_equipment_refire;
  if (component == 0 || index == nevr_combat::tac_pick::kLocalNoPlayer) {
    *why = "no local record: the component is absent or the local index is FFFFh";
    return false;
  }
  std::uint64_t table = 0;
  std::uint64_t records = 0;
  if (!read(static_cast<std::uintptr_t>(component + er::kIndexTableOffset), &table, sizeof table) ||
      !read(static_cast<std::uintptr_t>(component + er::kRecordsOffset), &records, sizeof records)) {
    *why = "the component's index table or records are unreadable";
    return false;
  }
  if (table == 0 || records == 0) {
    *why = "the component has no index table or no records";
    return false;
  }
  std::uint16_t dense = 0;
  if (!read(static_cast<std::uintptr_t>(table + static_cast<std::uint64_t>(index) * kIndexEntryStride), &dense, sizeof dense)) {
    *why = "the local index entry is unreadable";
    return false;
  }
  const std::uint64_t record = records + static_cast<std::uint64_t>(dense) * er::kRecordStride;
  if (!read(static_cast<std::uintptr_t>(record + er::kRecordValueOffset[1]), tac, sizeof *tac)) {
    *why = "the local record is unreadable";
    return false;
  }
  return true;
}

/// The line the probe logs for one read: the role, the read's phase label, the tac mod's text (its corpus name, or the hex form
/// when the corpus has none) and the source. The scenario's expect pattern matches this shape.
inline std::string LocalEquipLine(const std::string& role, const std::string& phase, const std::string& tacText) {
  return "[NEVR.SCENARIO] local equipment record: role=" + role + " phase=" + phase + " tac_mod=" + tacText +
         " source=local record";
}

}  // namespace nevr_scenario_local_equip
