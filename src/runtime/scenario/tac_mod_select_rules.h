#pragma once

// The rules of the scenario's tac-mod selection op (#2875, brief 20, B1 harness). Pure: no Windows, no game. The op
// (scenario/tac_mod_select.cpp) asks these whether a request may run. test_tac_mod_select_rules.cpp drives them on fake
// inputs.

#include <cstdint>
#include <string>

#include "runtime/combat/local_equip.h"

namespace nevr_scenario_tac_mod {

// The three tac mods the release line's veilnet names (src/runtime/combat/veilnet.cpp TacMod), by CSymbol64 hash.
inline constexpr std::uint64_t kUmbralVeil = 0xe32dc7c9d4804fb5ULL;   // "UMBRAL VEIL (smoke)"
inline constexpr std::uint64_t kPoint = 0xe32dc7cad6864aa4ULL;        // "POINT (point)"
inline constexpr std::uint64_t kOvercharge = 0xc8c33e48386618b6ULL;   // "OVERCHARGE (buff)"

// The tac mod slot's setter, CR15NetPlayerEquipmentCS::SetAbilitySlot (echovr.exe 0x140d43f00, RVA 0xD43F00). The op
// calls it at its entry through the equipment refire hook, which checked the setter's pinned body before it attached.
inline constexpr std::uint64_t kSetAbilitySlotRva = 0xD43F00;

// A player index of FFFFh means this machine has no player in the component (runtime/combat/tac_pick.cpp). The value is
// kLocalNoPlayer in local_equip.h; this branch adds no other definition of it.
inline constexpr std::uint32_t kNoPlayerIndex = nevr_combat::tac_pick::kLocalNoPlayer;

/// True for the three tac mods above; false for 0 and for any other symbol.
bool IsTacModSymbol(std::uint64_t symbol);

/// Why the request may not run, or "" when it may. The checks run in this order: the symbol must be a tac mod; the
/// component must be known (0 when no readable local player's record exists: EquipInit has not run for this player, or
/// this machine has no player in the component); and the index must not be kNoPlayerIndex.
std::string RefusalFor(std::uint64_t symbol, std::uint64_t component, std::uint32_t index);

}  // namespace nevr_scenario_tac_mod
