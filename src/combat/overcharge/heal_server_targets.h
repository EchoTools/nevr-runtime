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

}  // namespace nevr_combat_overcharge
