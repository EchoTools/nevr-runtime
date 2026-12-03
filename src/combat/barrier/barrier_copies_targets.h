#pragma once

// The game addresses and the stock bytes the barrier copies' value rows are pinned to (docs/adr/0050-combat-message-schema.md
// section 10: a component's targets header holds the addresses it hooks or reads; its rules header holds the decisions and
// the values it writes, barrier_copies_rules.h).
//
// The two copies behind EchoCombat's UMBRAL VEIL (mp_combat_ability_smoke, 94ba7ca09dcf7b0b, from the stock barrier
// b87ba2039b049d5e) and NEUTRON (mp_combat_ability_point, 94ba7ca39fc97e1a). Origin: he_is_the_cat's tools/veil_fx.py at
// 82ad7ba, read as text; the copies' names from his fix_smoke.py and fix_point.py. The values are copied from the module
// the binding replaces, src/runtime/combat/barrier_copies.h, and the binding's test compares them with that file byte for
// byte (src/combat/barrier/tests/barrier_copies_binding_test.cpp).
//
// Addresses are offsets from the module's base: a script's rows from its DLL's base. A stock byte is the byte the copy holds before a row writes it; a row whose bytes differ refuses its script.
// Pure: std only, no windows.h and no game memory.

#include <cstddef>
#include <cstdint>

namespace nevr_combat::barrier_copies_targets {

/// The two copies (their hashes are the copies' file names).
inline constexpr std::uint64_t kSmokeScript = 0x94ba7ca09dcf7b0bULL;  // mp_combat_ability_smoke: UMBRAL VEIL
inline constexpr std::uint64_t kPointScript = 0x94ba7ca39fc97e1aULL;  // mp_combat_ability_point: NEUTRON

/// The three value sites of each copy, from the DLL's base (veil_fx.py).
inline constexpr std::uint32_t kParamSymbolRva = 0x63FD;
inline constexpr std::uint32_t kPrimingShowRvaA = 0x6668;  // ShowModel node execute_node_b8a054bc (FUN_1800065F0)
inline constexpr std::uint32_t kPrimingShowRvaB = 0x74F8;  // ShowModel node execute_node_367b0674 (FUN_180007480)

/// `mov qword [rbp-29h], imm32` (48 c7 45 d7 + imm32); the stock imm32 is -1 (veil_fx.py). Its first four bytes are the opcode.
/// Read from the stock DLL b87ba2039b049d5e.dll (sha256 c24170ec292ae30d8d8923348b2dbbf9bd4db4bf79d3f922623bb0d2e1129a2b) at
/// VA 0x1800063FD with objdump: `mov QWORD PTR [rbp-0x29],0xffffffffffffffff`, bytes 48 c7 45 d7 ff ff ff ff.
inline constexpr std::size_t kParamSymbolLen = 8;
inline constexpr std::uint8_t kParamSymbolStock[kParamSymbolLen] = {0x48, 0xc7, 0x45, 0xd7, 0xff, 0xff, 0xff, 0xff};

}  // namespace nevr_combat::barrier_copies_targets
