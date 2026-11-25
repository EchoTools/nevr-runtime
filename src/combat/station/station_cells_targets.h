#pragma once

// The game addresses and bytes of the equipment station's icon grids (#600; he_is_the_cat's fix_station_cells.py, read as text,
// reconstructed as hooks on the station's script, mp_combat_equip_podium_logic e0fdfda9a944e8ff). A copy of the values in
// src/runtime/combat/station_cells.h at 6cc9babd6, in src/combat (S7 of the B19 cutover; ADR 0050 section 10). The old header
// keeps them until step B. The binding that exposes them, inert (nothing calls it), is src/runtime/combat/bindings/station_cells.cpp, and its test compares
// every value here with the old header's.
//
// The count is expression d45bb367, RVA 0x16710 (the stock function at 0x180016710); the position of a cell is expression
// 34396d3 newposition, RVA 0x1D130. The thread data both read is ctx[0x19] (the offset kThreadDataOffset); the script's
// max_icons is the int at kMaxIconsOffset of the script's data.

#include <cstddef>
#include <cstdint>

namespace nevr_combat::station_cells_targets {

/// The script's hash: scripts\e0fdfda9a944e8ff.dll.
inline constexpr std::uint64_t kScript = 0xe0fdfda9a944e8ffULL;
inline constexpr std::uint32_t kCountRva = 0x16710;
inline constexpr std::uint32_t kPositionRva = 0x1D130;
inline constexpr std::uintptr_t kThreadDataOffset = 0xc8;  // ctx[0x19]
inline constexpr std::uintptr_t kMaxIconsOffset = 0xb0;    // in the script's data, [*ctx + 0x68]

// `mov [rsp+8],rbx; mov [rsp+0x10],rbp; mov [rsp+0x18],rsi; push rdi`
inline constexpr std::uint8_t kCountPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
                                                  0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
// `mov [rsp+8],rbx; mov [rsp+0x18],r8; push rdi; sub rsp,0x70`
inline constexpr std::uint8_t kPositionPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x4c, 0x89, 0x44,
                                                     0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x70};

}  // namespace nevr_combat::station_cells_targets
