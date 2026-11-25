// Ported from he_is_the_cat's fix_dot_trigger.py (read as text at 82ad7ba).
#pragma once

// The DOT trigger script's decisions (mp_combat_grenade_dot_trigger, 4e8af51fe7d6af8c; docs/adr/0050-combat-message-schema.md
// section 10): which events the dispatcher must never deliver to the original, and the next node of a thread's transition from a
// given node and event. Pure: the standard library and the SDK's symbol hash only, no game memory and no Windows header, so the
// host GTest runs it. The game's addresses and bytes are in dot_trigger_targets.h, and the hooks that call these are the PC binding
// (src/runtime/combat/bindings/dot_trigger.cpp).
//
// Cat's claims about the copy (the three event threads never start, the node-to-transition mapping and the release transition to
// 0x5a04a5e5 frees the hand) are not confirmed; the stock file src/runtime/combat/dot_trigger.h states them as its claims block
// does. This header adds no fact.

#include <cstddef>
#include <cstdint>

#include "nevr/symbol_hash.h"

namespace nevr_combat::dot_field::dot_trigger {

// The detonator's three events the dispatcher's blocks compare; the original is never given them (IsTriggerEvent).
inline constexpr std::uint64_t kOnSpawnedRemote = 0x0360ce7dfc51dd43ULL;
inline constexpr std::uint64_t kOnDeposited = 0x088725a83299f252ULL;
inline constexpr std::uint64_t kOnTypeChanged = 0x71b428190a37733eULL;

// The event the original is given for a trigger event: a CSymbol64 no block of the dispatcher matches.
inline constexpr std::uint64_t kNoEvent = EchoVR::CSymbol64Hash("nevr_dot_trigger_no_event");

// The next node that ends a thread (Cat's `or rax,-1; ret`).
inline constexpr std::uint64_t kStop = ~std::uint64_t{0};
// The client's node after the trigger component is disabled for the owner (Cat's 0x5A04A5E5, unconfirmed).
inline constexpr std::uint64_t kReleaseTriggerNode = 0x5a04a5e5ULL;

// One row of the next-node table: at `node`, for `event` (or, when `zero_event_too`, also for event 0), the next node.
struct Row {
  std::uint64_t node;
  std::uint64_t event;
  std::uint64_t next;
  bool zero_event_too;
};

inline constexpr std::size_t kRowCount = 6;
inline constexpr Row kRows[kRowCount] = {
    {0x75014b69ULL, 0x33f5911416f09172ULL, kStop, true},
    {0xf8ab569bULL, 0x33f5911416f09172ULL, kStop, true},
    {0x8935bc5bULL, 0x56ccd1bd99a59d3bULL, kStop, true},
    {0xb0c42820ULL, 0xe32dc7dfd49f50a9ULL, kReleaseTriggerNode, false},
    {0xb0c42820ULL, 0x33f5841b26fb8162ULL, kReleaseTriggerNode, false},
    {0xb61a3584ULL, kOnTypeChanged, kReleaseTriggerNode, false},
};

// Whether `event` is one of the three the dispatcher must never deliver to the original.
inline bool IsTriggerEvent(std::uint64_t event) {
  return event == kOnSpawnedRemote || event == kOnDeposited || event == kOnTypeChanged;
}

// The event the original is given for `event`: kNoEvent for a trigger event, else `event`.
inline std::uint64_t EventForOriginal(std::uint64_t event) { return IsTriggerEvent(event) ? kNoEvent : event; }

// The next node for (`node`, `event`): the table's row when one matches, else the game's `stock`.
inline std::uint64_t NextNode(std::uint64_t node, std::uint64_t event, std::uint64_t stock) {
  for (const Row& row : kRows) {
    if (row.node != node) continue;
    if (row.event == event || (row.zero_event_too && event == 0)) return row.next;
  }
  return stock;
}

}  // namespace nevr_combat::dot_field::dot_trigger
