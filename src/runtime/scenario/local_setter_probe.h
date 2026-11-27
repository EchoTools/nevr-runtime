#pragma once

// The stock side of B1 (#2875): a read-only probe of the game's tac-mod setter, for this machine's player. Test builds only
// (NEVR_SCENARIO_CONTROL). One call of the setter writes at most one line, and only when the call is this machine's player's.
// It never changes a value and never calls the game's original: the setter's hook calls the original after the probe returns.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "runtime/combat/local_equip.h"  // nevr_combat::veilnet::kLocalNoPlayer (the same FFFFh value, one definition)

namespace nevr_scenario_setter_probe {

// The index word at component+0x130 holds the local player's sparse index in its low 16 bits, FFFFh when there is none
// (src/runtime/combat/veilnet.cpp, LocalEntry; src/runtime/combat/local_equip.h).
inline constexpr std::uint64_t kLocalIndexOffset = 0x130;
inline constexpr std::uint32_t kSparseIndexMask = 0xffff;  // the low 16 bits: the sparse index of a handle and of the index word
inline constexpr std::uint32_t kNoPlayerIndex = nevr_combat::veilnet::kLocalNoPlayer;

// A setter call's handle is (generation << 16) | sparse index (src/runtime/patch/equipment_refire_rules.h). It belongs to this
// machine's player when the component has a local player and the handle's sparse index is that player's.
inline bool IsLocalSet(std::uint32_t indexWord, std::uint32_t handle) {
  const std::uint32_t local = indexWord & kSparseIndexMask;
  return local != kNoPlayerIndex && (handle & kSparseIndexMask) == local;
}

// The one line a local set writes.
inline std::string LocalSetLine(const std::string& valueName, std::uint64_t component) {
  static const char* const kHex = "0123456789abcdef";
  constexpr int kNibbleBits = 4;
  constexpr int kTopShift = 64 - kNibbleBits;
  constexpr std::uint64_t kNibbleMask = 0xf;
  std::string hex;
  for (int shift = kTopShift; shift >= 0; shift -= kNibbleBits) hex += kHex[(component >> shift) & kNibbleMask];
  return "[NEVR.SCENARIO] local tac mod set value=" + valueName + " component=0x" + hex;
}

using ReadWord = std::function<bool(std::uint64_t address, std::uint32_t* out)>;
using NameOf = std::function<std::string(std::uint64_t value)>;
using Emit = std::function<void(const std::string& line)>;

// One setter call, read only. Returns true when the call was this machine's player's and its line was written.
inline bool OnTacModSet(const ReadWord& read, const NameOf& nameOf, const Emit& emit, std::uint64_t component,
                        std::uint32_t handle, std::uint64_t value) {
  if (component == 0) return false;
  std::uint32_t word = 0;
  if (!read(component + kLocalIndexOffset, &word)) return false;  // unreadable: nothing is written, nothing faults
  if (!IsLocalSet(word, handle)) return false;
  emit(LocalSetLine(nameOf(value), component));
  return true;
}

}  // namespace nevr_scenario_setter_probe
