// ceasefire_filter_targets.h: what the PAUSE cease-fire filter (brief 19 step A4b, #2869) needs from echovr.exe, pinned before
// anything is hooked. The pins hold addresses, bytes and symbols, never logic (the model is src/combat/equipment/equip_init_targets.h).
//
// Grades (as src/combat/drone/drone_kill_targets.h): FACT = read in the disassembly or the bytes; INFERRED = reasoned from reads, the
// basis is named; NOT ESTABLISHED = not read here.
//
// THE FUNCTION. DispatchComponentEvent is the one function every component event goes through (src/runtime/combat/veilnet.cpp,
// "Every component event goes through DispatchComponentEvent (+0x510060), SENDEVENTGLOBAL included"). Its signature is
// (gameSpace, eventSymbol, link, param, flags), as veilnet.cpp's dispatch_component_fn and the call src/combat/drone/drone_kill_targets.h
// kDeathNotifyDispatch records (call at 0x140ccf408; flags is the fifth argument, 1 there). It returns nothing the callers read.
//
// THE BYTES. FACT: read from the PC binary echovr.exe, read only. RVA 0x510060 is in .text (virtual address 0x1000, raw offset
// 0x400), so its file offset is 0x50f460, where the 16 bytes are `48 83 ec 58 48 8b 41 58 48 89 54 24 20 48 8d 54`. The first
// eight equal kPrologue below and the check the existing owner of this address makes before it hooks (src/runtime/combat/veilnet.cpp
// kDispatchComponentHead), byte for byte. They decode as two whole instructions with no RIP-relative operand and no relative branch,
// so a detour copies them unchanged. NOT ESTABLISHED: that a live process holds these bytes (another owner may already have hooked
// the entry); a mismatch at install writes nothing and says so (ceasefire_filter_rules.h, RefusedLine).
//
// THE EVENTS. FACT (the existing owner's constants, src/runtime/combat/veilnet.cpp EVT_CEASE_FIRE_OFF, EVT_LOCAL_CEASE_FIRE_OFF and
// EVT_LOCAL_CEASE_FIRE_TOGGLE): the three 64-bit symbols below. Their names are INFERRED from veilnet.cpp's comments (the symbol
// corpus), not read from the binary.
//
// CALL RATE. NOT ESTABLISHED. No ADR 0038 measurement of this function exists in the tree, and it carries every component event, so
// it may be hot (ADR 0051 rule 3). ceasefire_filter.h states what the binding does about that.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat::match_control::ceasefire_filter {

// The image base of echovr.exe (AGENTS.md "Reverse engineering": ImageBase 0x140000000). FACT.
inline constexpr std::uint64_t kImageBase = 0x140000000;

// DispatchComponentEvent's RVA. veilnet.cpp DISPATCH_COMPONENT_RVA; src/combat/drone/drone_kill_targets.h kDispatchComponentEvent.
inline constexpr std::uint64_t kDispatchRva = 0x510060;
inline constexpr std::uint64_t kDispatchVa = kImageBase + kDispatchRva;

// The bytes a hook overwrites: the first kPrologueSize bytes, two whole instructions (see THE BYTES).
inline constexpr std::size_t kPrologueSize = 8;
inline constexpr std::array<std::uint8_t, kPrologueSize> kPrologue = {
    0x48, 0x83, 0xEC, 0x58,  // SUB RSP,0x58
    0x48, 0x8B, 0x41, 0x58,  // MOV RAX,[RCX+0x58]
};

// The three events the filter drops while PAUSE is shown.
inline constexpr std::uint64_t kEventCeaseFireOff = 0xfd8c151be6f7f309ULL;          // nevt_to_server_disable_combat_cease_fire
inline constexpr std::uint64_t kEventLocalCeaseFireOff = 0x0ea31347147ad3c3ULL;     // evt_disable_combat_local_cease_fire
inline constexpr std::uint64_t kEventLocalCeaseFireToggle = 0x899131833bb7c5b9ULL;  // evt_toggle_combat_local_cease_fire

}  // namespace nevr_combat::match_control::ceasefire_filter
