#pragma once
// The pass-throughs of CR15NetDamageableCS::OnEnabledAfterComponents (PC 0x140d19080, process_damage_server_targets.h kDamageableEnable)
// and OnDisabledBeforeComponents (0x140d18790, kDamageableDisable). The install (damageable_enable_pass_install.cpp) attaches the disable
// entry, then the enable entry, each once its 16 pinned prologue bytes match. The enable entry records `this`, the damageable system
// ApplyDamageAndNotify takes as its first argument (the grades are at kDamageableEnable); the disable entry forgets it when that same system
// is disabled, so the op never takes a system the game has taken down. Each calls the stock function unchanged and changes nothing in the
// game. A client installs it in every build (its POWER BOOST use reads the recorded system); a server only in a scenario build.
//
// Why it exists: the scenario op `damage` (scenario/damage_op.cpp) needs the damageable system, and the apply pass-through notes it
// (binding_apply_damage_pass::g_last_system) only on a real hit, so on a server where nobody has been hit the op could not run. The enable
// runs when the system is enabled, before any hit.
//
// Why a sibling of g_last_system and not g_last_system itself: the OVERCHARGE self-cost clears g_last_system on every frame out of a match
// (TickSelfCost in runtime/combat/combat.cpp, when its switch is on), and the enable runs as the system comes up (INFERRED: as the level's
// component systems are enabled, before the match is in game; NOT MEASURED live), so a capture there would be cleared before the match
// starts. The enabled system is replaced by the next enable instead; the op prefers it (scenario/damage_op_rules.h ChooseSystem).
//
// How often (INFERRED, not hot): the function has no direct caller; its only references are its vtable slot and its unwind entry
// (kDamageableEnable), and its body registers the system's broadcaster listeners once (CBroadcaster::Listen), which a per-frame call would
// repeat. So it runs once per enable of a damageable system. The install's Info line and the new-system line below are the live count.
//
// This header includes no Windows header.
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/overcharge/process_damage_server_targets.h"

namespace nevr_combat::binding_damageable_enable {

// The stock OnEnabledAfterComponents: (this). It reads no other argument register: RDX, R8 and R9 are written before any read, at
// 0x140d190a4, 0x140d190f1 and 0x140d1913f; the only argument register it reads is RCX, at 0x140d1909a (node 100895202). Its RAX on return
// is passed back unchanged. Reconstructed in revault as echovr.exe 0x140d19080, node 100895202 (confidence M, 403 instructions covered).
// The node's UNRESOLVED list (its M reason) is 0x1400db950, 0x1400ee550, 0x1414ed51c and 0x1414ed4bc, and the address-taken handlers;
// its other callees are not listed as unresolved there.
using StockEnableFn = std::uintptr_t (*)(void* system);

// The stock OnDisabledBeforeComponents: (this). It reads RCX (its first memory read is of self + 0x80). RDX is written at 0x140d187ac, after the
// call to 0x1400db950 at 0x140d187a0; whether that callee reads RDX is not established. The entry passes RDX, R8 and R9 on unchanged, so the
// stock call gets exactly what the game passed, whatever it reads. Its RAX is passed back unchanged.
// Reconstructed in revault as echovr.exe 0x140d18790, node 100895197 (confidence M). Its callees fcn.1400db950, FUN_140d60e50 and
// FUN_140f8e150 are UNRESOLVED there, so that node establishes the 28 instructions of this function and not the callees' bodies.
using StockDisableFn = std::uintptr_t (*)(void* system, std::uint64_t a2, std::uint64_t a3, std::uint64_t a4);

// The stock functions, null until the install publishes them.
inline StockEnableFn g_stock_enable = nullptr;
inline StockDisableFn g_stock_disable = nullptr;

// The damageable system that was last enabled and has not been disabled since. Null until the first enable after the install.
inline std::atomic<void*> g_enabled_system{nullptr};

// The number of enables the entry has seen.
inline std::atomic<std::uint64_t> g_enables{0};

// Called when an enable names a system other than the one recorded (the install sets it to the line that says so). May be null.
inline void (*g_on_new_system)(std::uint64_t enables) = nullptr;

inline constexpr const char* kEnableHookName = "CR15NetDamageableCS::OnEnabledAfterComponents pass-through";
inline constexpr const char* kDisableHookName = "CR15NetDamageableCS::OnDisabledBeforeComponents pass-through";

// The entry the install attaches: records the system, then runs the stock function with the same argument and returns its result.
inline std::uintptr_t DamageableEnablePassThroughEntry(void* system) {
  if (g_stock_enable == nullptr) return 0;
  const std::uint64_t enables = g_enables.fetch_add(1, std::memory_order_relaxed) + 1;
  void* const previous = g_enabled_system.exchange(system, std::memory_order_acq_rel);
  if (previous != system && g_on_new_system != nullptr) g_on_new_system(enables);
  return g_stock_enable(system);
}

// The entry the install attaches to the disable: forgets the recorded system when it is the one being disabled (before the stock call takes
// it down), leaves another one alone, then runs the stock function with the same arguments and returns its result.
inline std::uintptr_t DamageableDisablePassThroughEntry(void* system, std::uint64_t a2, std::uint64_t a3, std::uint64_t a4) {
  if (g_stock_disable == nullptr) return 0;
  void* expected = system;
  g_enabled_system.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
  return g_stock_disable(system, a2, a3, a4);
}

// The index of the first byte of `live` that differs from the pinned 16 bytes `pin`, or their count when none does.
inline std::size_t FirstPrologueDifference(const std::uint8_t* live, const nevr_combat_overcharge::Prologue& pin) {
  for (std::size_t i = 0; i < nevr_combat_overcharge::kPrologueBytes; ++i) {
    if (live[i] != pin[i]) return i;
  }
  return nevr_combat_overcharge::kPrologueBytes;
}

// Attaches the disable pass-through, then the enable pass-through, at echovr.exe's image base (damageable_enable_pass_install.cpp; a client
// installs it always, a server only under NEVR_SCENARIO_CONTROL). Returns false when either is not attached; the enable is never attached without the disable, so a
// recorded system is always forgotten when the game disables it. A mismatch is reported at Warning there. A second call returns the first
// call's result without writing.
bool InstallDamageableEnable(std::uintptr_t imageBase);

}  // namespace nevr_combat::binding_damageable_enable
