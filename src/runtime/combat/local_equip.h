#pragma once

// The local player's equipment component and index (runtime/combat/tac_pick.cpp), for the scenario's tac-mod selection op
// (#2875, brief 20). The component is EquipInit's cs argument, kept by the observer; it is 0 until EquipInit has run for this
// player.

#include <cstdint>

namespace nevr_combat::tac_pick {

/// The index that means "this machine has no player in the component" (cs+0x130 holds FFFFh; runtime/combat/tac_pick.cpp).
inline constexpr std::uint32_t kLocalNoPlayer = 0xffff;

/// The local player's component (cs), or 0 before EquipInit has run for this player, or when its record is not readable.
std::uint64_t LocalEquipComponent();

/// The local player's index in that component (cs+0x130, low 16 bits), or kLocalNoPlayer when there is no local record.
std::uint32_t LocalEquipIndex();

}  // namespace nevr_combat::tac_pick
