// Ported from he_is_the_cat's fix_dot_trigger.py (read as text at 82ad7ba).
#pragma once

// The DOT trigger script's decisions (mp_combat_grenade_dot_trigger, 4e8af51fe7d6af8c; docs/adr/0050-combat-message-schema.md
// section 10): which events the dispatcher must never deliver to the original, and the next node of a thread's transition from a
// given node and event. Pure: the standard library and the SDK's symbol hash only, no game memory and no Windows header, so the
// host GTest runs it. The game's addresses and bytes are in dot_trigger_targets.h, and the hooks that call these are the PC binding
// (src/runtime/combat/bindings/dot_trigger.cpp).
//
// What the decisions rest on, with what is read and what is Cat's claim, unconfirmed (carried from the file this binding replaced):
//
// The DOT FIELD's remote trigger script, mp_combat_grenade_dot_trigger (4e8af51fe7d6af8c) (#2242, H-DOTT; the port of
// he_is_the_cat's fix_dot_trigger.py, read as text at 82ad7ba). The copy is the stock detonator script (190ed14fe3da5ed1)
// made on the player's machine by the rekey (content_pack_build attaches it; PLAN-v7 4.2). Cat's tool byte-patches the
// copy: three event-id immediates and five next-node rewires. Here the same behaviour is two hooks on the copy, so the
// copy's bytes stay the stock bytes (PLAN-v7 4.3):
//
// 1. Event dispatch (rva 0xB870, FUN_18000B870, per event). The function compares its event (a qword at *rdx) with nine
//    constants, one block each, and reads nothing else of *rdx outside a matched block. Three of the constants are the
//    detonator's onspawnedremote, ondeposited and ontypechanged events (0x0360ce7dfc51dd43, 0x088725a83299f252,
//    0x71b428190a37733e), the ones Cat's tool writes junk over. The hook hands the original a local copy whose event is
//    CSymbol64("nevr_dot_trigger_no_event"), which no block matches. Cat claims those three threads therefore never start
//    (unconfirmed here; see the claims block below). Every other event passes through unchanged.
// 2. Next node (rva 0xBD00, resolve_next_node, per node transition of the script's threads). It takes the node in rcx and
//    the event in rdx. Six table rows (the plan's 8.1 next-node line) return the next node Cat's rewires return: -1 ends the thread
//    (Cat's `or rax,-1; ret`). Cat's E16 mapping names 0x5a04a5e5 as the client's "disable the trigger component" node
//    (unconfirmed here; see the claims block below). Three rows also match
//    event 0. Any other pair takes the game's next node.
//
// Owns FUN_18000B870 (0xB870..0xBD00) and resolve_next_node (0xBD00..0xCDD0) of 4e8af51fe7d6af8c; inputs: the copy's bytes
// at those two RVAs (the stock detonator's, checked by the script hook table's prologue rows), the event at *rdx of the
// dispatcher, the node in rcx and the event in rdx of resolve_next_node.
//
// Cat's claims, NOT confirmed here (none is checked against stock behaviour, Cat's built image, or a live run; each needs a
// B008 row through nevr-pm before it is relied on):
//   - the three event handlers never start their threads in the copy (item 1 above);
//   - the node-to-transition mapping of script_lifts.md E16, including 0x5a04a5e5 as the client's "disable the trigger
//     component" node (item 2 above);
//   - the release transition to 0x5a04a5e5 frees the hand, so the gun fires again;
//   - the field holds still with stick_to_geo off.
//
// Cat's eight patch sites (the three event immediates and the five rewired next nodes, fix_dot_trigger.py) are
// pinned, not written: their stock bytes are pins of the copy, checked with the two prologues before anything is installed.
// A copy whose bytes differ at any one of them runs stock as a whole, as Cat's tool refuses the whole copy. The
// node-to-site mapping (which site is which transition, and the value each returns) is in docs/quest/combat/script_lifts.md
// (E16); the pins check the bytes, and the rows above are that mapping's behaviour.
//
// ADR 0038: both hooks are per-event, not per-frame. The dispatch runs once per event the script receives; resolve_next_node
// once per node transition of a running DOT trigger, a handful per throw. Each does a constant-size compare (three, six),
// so neither is on a per-frame path and no measurement is needed.
//
// The gate is the script hook table's, not a combat group: the DOT FIELD has no combat.* key of its own, so combat.cpp calls
// Register ungated, beside the DOT FIELD fix (#2805).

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
