#pragma once
// The pass-throughs of CR15NetDamageableCS::OnEnabledAfterComponents (PC 0x140d19080, process_damage_server_targets.h kDamageableEnable)
// and OnDisabledBeforeComponents (0x140d18790, kDamageableDisable). The install (damageable_enable_pass_install.cpp) attaches the disable
// entry, then the enable entry, each once its 16 pinned prologue bytes match. The enable entry records `this`, the damageable system
// ApplyDamageAndNotify takes as its first argument (the pinned address is kDamageableEnable in process_damage_server_targets.h);
// the disable entry forgets it when that same system is disabled, so the op never takes a system the game has taken down. Each calls the
// stock function unchanged and changes nothing in the game. A client installs it in every build (its POWER BOOST use reads the recorded system); a server only in a scenario build.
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
// How often (INFERRED, not hot): no measured call reaches it directly. Four indirect call edges from two functions are inferred from
// the vtable, not measured: the class constructor (0x140C942D0) and 0x140CA3450. Its body registers the system's broadcaster listeners
// (0x140F80ED0, CBroadcaster::Listen per AGENTS.md; eight call sites among its measured callees), which a per-frame call would repeat.
// So it runs once per enable of a damageable system. The install's Info line and the new-system line below are the live count.
//
// This header includes no Windows header.
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/overcharge/process_damage_server_targets.h"

namespace nevr_combat::binding_damageable_enable {

// The stock OnEnabledAfterComponents: (this). It reads RCX only, at 0x140d1909a (MOV RDI, RCX). RDX, R8 and R9 are each written before any
// read, at 0x140d190a4, 0x140d190f1 and 0x140d1913f. Its RAX on return is passed back unchanged. Its body is reconstructed from the
// disassembly and is not yet proven. Its measured direct callees: 0x140f80ed0 (eight call sites, the broadcaster's listen); 0x1400ce370
// (eight call sites, a checked copy of 14 instructions, read in full); 0x1414ed4bc and 0x1414ed51c (a locked id handoff; their lock and
// sleep calls are not read); 0x140107f80 and 0x140107fd0 (a hash pair, not read); 0x1400db950 (returns its argument, read in full);
// 0x1400ee550 and 0x140d0e350 (each read for its first 60 instructions only).
using StockEnableFn = std::uintptr_t (*)(void* system);

// The stock OnDisabledBeforeComponents: (this). It reads RCX only: its first memory read is of this + 0x80, and the call at 0x140d187a0
// passes that value to 0x1400db950, which returns it and reads nothing else (two instructions, read in full). RDX is written at
// 0x140d187ac, after that call; R8 is written at 0x140d187c4 before any read; R9 is not read. The entry passes RDX, R8 and R9 on unchanged,
// so the stock call gets exactly what the game passed. Its RAX is passed back unchanged.
// Its callees, read: 0x140d60e50 (34 instructions) calls vtable slot 0 of the object at each entry's +0x8 with (object, this), over the list
// at owner+0xbd8, under the lock at list+0x38. 0x140f8e150 (48 instructions) removes each listener entry whose target is this, or, when this
// is null, the container; its removal call 0x140f8df20 is not read. The disable's own 28 instructions are reconstructed and not yet proven.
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
