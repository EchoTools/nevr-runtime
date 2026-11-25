#pragma once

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
// Cat's eight patch sites (the three event immediates and the five rewired next nodes, fix_dot_trigger.py:94-114) are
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
// Register ungated, beside dot_script (#2805).

#include <cstddef>
#include <cstdint>

#include "nevr/symbol_hash.h"

namespace nevr_combat::dot_trigger {

inline constexpr std::uint64_t kScript = 0x4e8af51fe7d6af8cULL;  // mp_combat_grenade_dot_trigger
inline constexpr std::uint32_t kDispatchRva = 0xB870;            // FUN_18000B870 (..0xBD00)
inline constexpr std::uint32_t kNextNodeRva = 0xBD00;            // resolve_next_node (..0xCDD0)

// The bytes at each RVA in the stock detonator script (190ed14fe3da5ed1.dll, revault): the dispatcher's first 16,
// `push rbx; push rdi; sub rsp,0x28; movabs rax, imm64`, and the next-node function's first 10, `mov eax, 0x80c21f22;
// cmp rcx, rax; jg rel32`. The copy's bytes at these two places are the stock bytes, because Cat's patches are elsewhere.
inline constexpr std::uint8_t kDispatchPrologue[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48,
                                                     0xb8, 0xf2, 0xc4, 0xe6, 0xb7, 0x89, 0x48, 0x0c};
inline constexpr std::uint8_t kNextNodePrologue[] = {0xb8, 0x22, 0x1f, 0xc2, 0x80, 0x48, 0x3b, 0xc8, 0x0f, 0x8f};

/// The three events the dispatcher's blocks compare and the original must never be given (the detonator's
/// onspawnedremote, ondeposited and ontypechanged; Cat's immediates at the event sites below).
inline constexpr std::uint64_t kOnSpawnedRemote = 0x0360ce7dfc51dd43ULL;
inline constexpr std::uint64_t kOnDeposited = 0x088725a83299f252ULL;
inline constexpr std::uint64_t kOnTypeChanged = 0x71b428190a37733eULL;

/// The event id the original is given for a trigger event: a CSymbol64 no block of the dispatcher matches.
inline constexpr std::uint64_t kNoEvent = EchoVR::CSymbol64Hash("nevr_dot_trigger_no_event");

/// Cat's eight sites in the stock detonator script (190ed14fe3da5ed1.dll, sha256 9f2ea50b1fed927406d802308ea16de94135b8e21b20e3dca8385cdc0703c36e),
/// as `objdump -d` reads them. Each is a pin of the copy (see the header comment): its bytes, checked before any hook.
inline constexpr std::size_t kEventSiteCount = 3;
inline constexpr std::size_t kNodeSiteCount = 5;
inline constexpr std::size_t kSitePinCount = kEventSiteCount + kNodeSiteCount;
/// The event site is a `movabs rax, imm64`: the event is the immediate, two bytes after the instruction's start.
inline constexpr std::uint32_t kMovabsImmOffset = 2;
/// resolve_next_node ends here (it runs from kNextNodeRva).
inline constexpr std::uint32_t kNextNodeEndRva = 0xCDD0;

/// Event sites: the movabs at each RVA, whose imm64 (the bytes at RVA + kMovabsImmOffset) is one of the three events.
inline constexpr std::uint32_t kEventSiteRva[kEventSiteCount] = {0xBA9A, 0xBB22, 0xBBAA};
inline constexpr std::uint8_t kEventSiteBytes[kEventSiteCount][8] = {
    {0x43, 0xdd, 0x51, 0xfc, 0x7d, 0xce, 0x60, 0x03},  // delegate_onspawnedremote, 0x0360ce7dfc51dd43
    {0x52, 0xf2, 0x99, 0x32, 0xa8, 0x25, 0x87, 0x08},  // delegate_ondeposited, 0x088725a83299f252
    {0x3e, 0x73, 0x37, 0x0a, 0x19, 0x28, 0xb4, 0x71},  // delegate_ontypechanged, 0x71b428190a37733e
};

/// Node sites: each is `mov eax, <stock next node>; ret` at its RVA, the stock value Cat's rewire replaces (ret-terminated, so the
/// 6 bytes are the whole site). The stock next node is the imm32; the header's rows are what each one becomes.
inline constexpr std::uint32_t kNodeSiteRva[kNodeSiteCount] = {0xC3C1, 0xCD59, 0xC658, 0xC8F1, 0xC927};
inline constexpr std::uint8_t kNodeSiteBytes[kNodeSiteCount][6] = {
    {0xb8, 0xf5, 0x5a, 0x41, 0x70, 0xc3},  // onspawnedlocal: stock next 0x70415af5, rewired to -1
    {0xb8, 0x9c, 0xb2, 0xd4, 0x7f, 0xc3},  // autorun: stock next 0x7fd4b29c, rewired to -1
    {0xb8, 0xa6, 0xd5, 0x21, 0x65, 0xc3},  // server onstatechanged: stock next 0x6521d5a6, rewired to -1
    {0xb8, 0xec, 0xf5, 0x4d, 0xac, 0xc3},  // client onstatechanged, activated: stock next 0xac4df5ec, rewired to kReleaseTriggerNode
    {0xb8, 0x85, 0x6a, 0xbf, 0xca, 0xc3},  // client onstatechanged, Exploded: stock next 0xcabf6a85, rewired to kReleaseTriggerNode
};

/// The next node a thread's `or rax,-1; ret`: the thread ends.
inline constexpr std::uint64_t kStop = ~std::uint64_t{0};

/// The client's node after the trigger component is disabled for the owner (Cat's 0x5A04A5E5).
inline constexpr std::uint64_t kReleaseTriggerNode = 0x5a04a5e5ULL;

/// One row of the next-node table: at `node`, for `event` (or, when `zero_event_too`, also for event 0), the next node.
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
    {0xb61a3584ULL, 0x71b428190a37733eULL, kReleaseTriggerNode, false},
};

/// Whether `event` is one of the three the dispatcher must never deliver to the original.
bool IsTriggerEvent(std::uint64_t event);

/// The event the original is given for `event`: kNoEvent for a trigger event, else `event`.
std::uint64_t EventForOriginal(std::uint64_t event);

/// The next node for (`node`, `event`): the row's when one matches, else `stock` (the game's).
std::uint64_t NextNode(std::uint64_t node, std::uint64_t event, std::uint64_t stock);

/// Registers both hooks with the script hook table. Once. Called from combat.cpp (#2805).
void Register();

#ifdef NEVR_TEST_HOOKS
void ResetForTest();
#endif

}  // namespace nevr_combat::dot_trigger
