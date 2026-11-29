// drone_observer_rules.h: the pure decisions the drone observers make from values the game passes them (seam S54).
// No game memory is read here, no call is made into the game, and nothing is logged: the owner (runtime/combat/bindings/drone_observers.cpp, ADR 0039) reads
// the game and hands these functions the words it read.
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
