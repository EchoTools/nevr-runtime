#pragma once
// The entry points of the HealServer binding that the install (heal_server_install.cpp) attaches: a pass-through, so that the stock
// HealServer runs for everything that is not POWER BOOST's (option B, coordinator decision 07:00). This header includes no Windows
// header, so the binding, its native tests and the install can all see it.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal, which routes the markers
// before Real_Heal and calls Real_Heal for every other amount.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/overcharge/heal_server_targets.h"

namespace binding_heal_server {

// The stock HealServer: (damageable system, index, amount, a4, a5). Its trampoline is what MinHook writes when the install attaches.
using StockHealFn = void (*)(void* self, std::uint32_t index, float amount, std::uint64_t a4, std::uint64_t a5);
extern StockHealFn g_stock_heal;

// The pass-through detour: a marker is routed and never reaches g_stock_heal; every other amount goes to g_stock_heal unchanged.
void HealServerPassThroughEntry(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5);

// The prologue check the install makes before it writes: true when the live bytes at the target are the pinned ones.
inline bool PrologueMatches(const std::uint8_t* live) {
  return std::memcmp(live, nevr_combat_overcharge::kHealServerPrologue.data(), nevr_combat_overcharge::kHealServerPrologueBytes) == 0;
}

}  // namespace binding_heal_server
