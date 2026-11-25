#pragma once

// Ported from he_is_the_cat's fix_orb_pause.py (EchoCombat slice 7 PR 7, #600; read as text, through the stock reconstruction
// src/runtime/combat/orb_pause.h, which names it as the source of these rules).
//
// The spawn orbs of PAUSE: the pure decision of the PC binding in src/runtime/combat/bindings/orb_pause.cpp.
//
// The pinned bytes and the constants below are copied from that header, and the decisions are stated here. The old file keeps
// running until the cutover commit removes it. Nothing in this header reads game memory, logs or calls the game.
//
// The orb node reads the replicated symbol spawn_access through the script's field accessor. The match is live when that
// value is set and is not pre_match; while PAUSE is on, the value the node acts on is pre_match, so the spawn orbs are the
// pre-match orbs.

#include <cstddef>
#include <cstdint>

#include "combat/match_control/match_control_announce_rules.h"

namespace nevr_combat::match_control::orb_pause {

inline constexpr std::uint64_t kScript = 0xe57332952e1cd478ULL;
inline constexpr std::uint32_t kNodeRva = 0x104C0;
// The node's id: the dword the script's id dispatch compares. It is a 32-bit id, not the 64-bit hash of the node's name.
inline constexpr std::uint32_t kNodeId = 0xEE90948D;
inline constexpr std::uint32_t kAccessorSlotRva = 0x411A0;
inline constexpr std::uint32_t kSpawnAccessFieldIdRva = 0x40B64;

inline constexpr std::uint64_t kPreMatch = 0x6f6337a43f136354ULL;  // CSymbol64("pre_match")
inline constexpr std::uint64_t kUnset = ~std::uint64_t{0};

// `sub rsp, 0x378; mov rax, 0x9de606e496cee8a3` (spawn_access): the node's first bytes.
inline constexpr std::uint8_t kNodePrologue[] = {0x48, 0x81, 0xec, 0x78, 0x03, 0x00, 0x00, 0x48, 0xb8,
                                                 0xa3, 0xe8, 0xce, 0x96, 0xe4, 0x06, 0xe6, 0x9d};

/// Whether the match is live for a spawn_access value: set, and not pre_match.
inline bool Live(std::uint64_t spawn_access) { return spawn_access != kUnset && spawn_access != kPreMatch; }

/// The value the orb acts on: pre_match while PAUSE is on, else the one read.
inline std::uint64_t Acted(std::uint64_t spawn_access, PauseState paused) {
  return paused == PauseState::kOn ? kPreMatch : spawn_access;
}

/// Whether an accessor call is the spawn_access read the node makes: inside the node, for the spawn field only. The field is
/// compared on its low dword (the id is a dword), so the upper half of the field value is not part of the comparison.
inline bool IsSpawnAccessRead(std::uint32_t spawn_field, bool in_node, std::uint64_t field) {
  return in_node && static_cast<std::uint32_t>(field) == spawn_field;
}

}  // namespace nevr_combat::match_control::orb_pause
