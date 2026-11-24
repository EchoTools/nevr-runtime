#pragma once

// The decision half of the shared magazine's frisbee-disable skip (brief 13 item 1, DOT FIELD). It includes no Windows header and
// calls no Windows function, so a host build runs its test (src/combat/shared_magazine/tests); the detour that uses it is
// shared_magazine.cpp (the MinHook binding, which a host build does not compile).
//
// Node 849d6789 of the shared magazine script (190ed14fe6c74dd3, mp_combat_grenade_core) runs when a thrown grenade explodes
// (the thread the event 0xd15af7a86bf42202 starts, through the state switch's "Exploded" case, behind node 5cb3552e and node
// 258fdd79). Its executor, FUN_180011f00 at RVA 0x11F00, asks the engine to disable the R14Frisbee component on the
// magazine's actor (enable flag 0). The DOT FIELD and the drone have no such component, so each explode logged "Scriptnode
// can't find actor/component ... Node UUID: 849d6789 ... Target Component: 0x84C65832F0B8B181". The condition that gates the
// node (node 5cb3552e, func_2230 at RVA 0x22230, "magazine type != arc") starts with the same 14 bytes as the one
// shared_magazine.h already wraps at 0x1F290 (kConditionPrologue); the rest of the function is not compared, and the twin's own
// offsets differ. So the executor can ask it for the type: it reads the type through the accessor slot the fix already replaces,
// for the node entry the executor itself receives.

#include <cstddef>
#include <cstdint>

#include "runtime/combat/shared_magazine.h"

namespace nevr_combat::shared_magazine {

/// Node 849d6789's executor, `std::uint64_t (void* node_entry)` (rcx in, rax out). The script's dispatcher tail-jumps to it.
inline constexpr std::uint32_t kFrisbeeDisableRva = 0x11F00;
inline constexpr std::uint64_t kFrisbeeDisableNode = 0x849d6789ULL;

/// Node 5cb3552e's condition, func_2230: `bool (node entry)`, "type != arc", the twin of the condition at kConditionRva
/// (the same 14 first bytes, kConditionPrologue; the rest is not compared). The executor calls it to read the type;
/// it is pinned, not hooked.
inline constexpr std::uint32_t kExplodedConditionRva = 0x22230;

/// CSymbol64 of R14Frisbee, the component the executor disables.
inline constexpr std::uint64_t kFrisbeeComponent = 0x84c65832f0b8b181ULL;

/// What the executor returns for a node that is done: the value read_context_variables returns on a stock success, which
/// resolve_next_node(849d6789, .) turns into the chain's end (0x1849d6789).
inline constexpr std::uint64_t kNodeDone = 0;

/// The executor's first 0x39 bytes, through `mov r8, kFrisbeeComponent`: the component the skip exists for is part of
/// the check. Neither of the first two instructions (`mov r11, rsp; sub rsp, 0x58`, 7 bytes) is rip-relative, so
/// MinHook moves them as they are.
inline constexpr std::uint8_t kFrisbeeDisablePrologue[] = {
    0x4c, 0x8b, 0xdc, 0x48, 0x83, 0xec, 0x58, 0x48, 0x8b, 0x01, 0x49, 0xc7, 0x43, 0xd0, 0xff, 0xff, 0xff, 0xff, 0x49,
    0xc7, 0x43, 0xe8, 0xff, 0xff, 0xff, 0xff, 0x49, 0xc7, 0x43, 0xc8, 0x00, 0x00, 0x00, 0x00, 0x49, 0xc7, 0x43, 0xd8,
    0xff, 0xff, 0xff, 0xff, 0xc6, 0x44, 0x24, 0x48, 0x00, 0x49, 0xb8, 0x81, 0xb1, 0xb8, 0xf0, 0x32, 0x58, 0xc6, 0x84};

/// Whether node 849d6789 is skipped: its actor's magazine type was read and is a dot or a drone, which carry no frisbee
/// component. A type that was not read (the condition did not reach the type field) keeps the stock executor.
inline bool SkipsFrisbeeDisable(bool type_seen, std::uint64_t type) {
  return type_seen && (type == kDot || type == kDrone);
}

}  // namespace nevr_combat::shared_magazine
