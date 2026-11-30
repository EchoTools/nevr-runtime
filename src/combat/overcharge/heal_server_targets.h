// heal_server_targets.h: the PC address and prologue of HealServer (echovr.exe VA 0x140CECC40, RVA 0xCECC40; the image base is
// 0x140000000), the bind site of the binding in src/runtime/combat/bindings/heal_server.cpp.
//
// Grade: FACT for the read. The address and the 13 prologue bytes were read from the PC binary (file offset 0xcec040, section
// .text, read-only; the commit message's Commands line records the method) and equal the ones the live PowerBoost install checks
// before it writes: src/runtime/combat/powerboost.cpp:107 (HEAL_RVA) and :108 (HEAL_BYTES), compared at powerboost.cpp:2644. The body's size (552 bytes) and callers are the body's own
// header (src/combat/overcharge/heal_server.cpp:1), which is unproven (the debt in the binding's header).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_overcharge {

// The image base of echovr.exe, and HealServer's RVA (powerboost.cpp:107). The VA is the base plus the RVA.
inline constexpr std::uint64_t kHealServerImageBase = 0x140000000ull;
inline constexpr std::uint64_t kHealServerRva = 0xCECC40ull;
inline constexpr std::uint64_t kHealServerVa = kHealServerImageBase + kHealServerRva;

// The bytes at the target that the install compares before it writes (powerboost.cpp:108, HEAL_BYTES, 13 bytes).
inline constexpr std::size_t kHealServerPrologueBytes = 13;
using HealServerPrologue = std::array<std::uint8_t, kHealServerPrologueBytes>;
inline constexpr HealServerPrologue kHealServerPrologue = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x56, 0x57,
                                                           0x41, 0x56, 0x48, 0x83, 0xec, 0x70};

// The five functions the body calls and the one data word it reads, as the body's own header names them (heal_server.cpp:16-22). Each RVA
// is the call target at the call site inside HealServer in echovr.exe (read with ReVault `revault_disassemble 0x140cecc40`: CALL
// 0x140cece70 at 0x140cecc80, CALL 0x140d09db0 at 0x140cecd20, CALL 0x140d43c70 at 0x140cecd3b, CALL 0x1401c92d0 at 0x140cecd95,
// CALL 0x1405100a0 at 0x140cece48; the word is `MOV EAX, [0x141ffcea0]` at 0x140cecd9a). The first 8 bytes of each callee were read
// with `revault_read_memory`; the install compares them before it stores the address (logging.md Rule 6).
inline constexpr std::size_t kHealCalleePrologueBytes = 8;
struct HealCalleePin {
  const char* name;
  std::uint64_t rva;
  std::array<std::uint8_t, kHealCalleePrologueBytes> prologue;
};
inline constexpr std::size_t kHealCalleeCount = 5;
inline constexpr std::array<HealCalleePin, kHealCalleeCount> kHealCallees = {{
    {"UpdateWeaponSystem", 0xCECE70ull, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x55, 0x56, 0x57}},
    {"IsPlayerInUnassignedWeaponState", 0xD09DB0ull, {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b}},
    {"CompareSyncFields", 0xD43C70ull, {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74}},
    {"ResolveHandle", 0x1C92D0ull, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c}},
    {"SendMessage", 0x5100A0ull, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x4c, 0x89, 0x4c}},
}};
// The data word g_InvalidHandle (VA 0x141ffcea0): the install reads the live dword. Its bytes in the file are ff ff ff ff.
inline constexpr std::uint64_t kHealInvalidHandleRva = 0x1FFCEA0ull;

}  // namespace nevr_combat_overcharge
