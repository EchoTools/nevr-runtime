// drone_observer_rules.h: the pure decisions the drone observers make from values the game passes them (seam S54).
// No game memory is read here, no call is made into the game, and nothing is logged: the owner (runtime/combat/bindings/drone_observers.cpp, ADR 0039) reads
// the game and hands these functions the words it read.
//
// The data layout rests on ReVault node 100895210, grade M (CEnableComponentNode::Enter 0x1412478d0, project echovr, binary
// echovr.exe): Enter reads its data block (RDX, kept in RDI) as actor [RDI], scope [RDI+0x8] (compared with -1), system
// [RDI+0x10], component [RDI+0x18] and the enable word as a dword at [RDI+0x20] (CMP dword [RDI+0x20],0 at 0x141247a09).
// drone_observer_targets_test.cpp checks EnableDataOffset against those five offsets.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_drone_observers {

// CEnableComponentNode::Enter(node, data): data is five words, as runtime/combat/bindings/drone_observers.cpp EnableEnterHook reads them.
inline constexpr std::size_t kEnableDataWords = 5;
inline constexpr std::size_t kActorWord = 0;
inline constexpr std::size_t kScopeWord = 1;
inline constexpr std::size_t kSystemWord = 2;
inline constexpr std::size_t kComponentWord = 3;
inline constexpr std::size_t kEnableWord = 4;
inline constexpr std::size_t kDataWordBytes = 8;

// The byte offset of a data word in Enter's data block.
constexpr std::size_t EnableDataOffset(std::size_t word) { return word * kDataWordBytes; }

struct EnableNodeFact {
  std::uint64_t actor;
  std::uint64_t system;
  std::uint64_t component;
  std::uint32_t enable;  // the low 32 bits of the enable word: the game reads it as a 32-bit value
};

// The scope word is not part of the fact: no decision of the observers reads it.
constexpr EnableNodeFact DecodeEnableNode(const std::array<std::uint64_t, kEnableDataWords>& data) {
  return EnableNodeFact{data[kActorWord], data[kSystemWord], data[kComponentWord], static_cast<std::uint32_t>(data[kEnableWord])};
}

// True when the N bytes at `at` equal the pinned prologue, byte for byte. A caller passes a pointer to at least N readable bytes.
template <std::size_t N>
constexpr bool PrologueMatches(const std::uint8_t* at, const std::array<std::uint8_t, N>& pinned) {
  for (std::size_t i = 0; i < N; ++i) {
    if (at[i] != pinned[i]) return false;
  }
  return true;
}

}  // namespace nevr_combat_drone_observers
