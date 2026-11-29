// The install of HealServer's pass-through (option B, coordinator decision 07:00): it checks the pinned prologue bytes, then attaches
// binding_heal_server::HealServerPassThroughEntry with MinHook and keeps the trampoline as the stock HealServer. It is the one binding
// file that includes a Windows header (through core/hooking.h); the binding and its body stay free of it. Inert until the cutover calls
// InstallHealServer.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal hook, which the repo's
// src/runtime/combat/powerboost.cpp installs with DetourAttach after the same prologue check.
#include <cstddef>
#include <cstdint>

#include "core/hooking.h"
#include "runtime/combat/bindings/heal_server_entry.h"

namespace binding_heal_server_install {

// Attaches the pass-through at echovr.exe's image base. Returns false, with nothing attached, when the prologue bytes at the pinned
// address differ from the pin, or when the hook does not attach. On success the stock HealServer's trampoline is g_stock_heal.
inline bool InstallHealServer(std::uintptr_t imageBase) {
  const std::uintptr_t target = imageBase + nevr_combat_overcharge::kHealServerRva;
  if (!binding_heal_server::PrologueMatches(reinterpret_cast<const std::uint8_t*>(target))) return false;
  PVOID stock = reinterpret_cast<PVOID>(target);
  if (Hooking::Attach(&stock, reinterpret_cast<PVOID>(&binding_heal_server::HealServerPassThroughEntry)) == FALSE) return false;
  binding_heal_server::g_stock_heal = reinterpret_cast<binding_heal_server::StockHealFn>(stock);
  return true;
}

}  // namespace binding_heal_server_install
