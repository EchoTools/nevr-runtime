// The PC step of OVERCHARGE's self-cost (src/combat/overcharge/self_cost.h): one tick for one user. It reads the user's row in the damageable system
// and takes the cost through the game's own apply path, as EchoCombat's SelfDamageTick did (he_is_the_cat's plugin/powerboost.cpp, heisthecat31/
// EchoCombat, c3ff4b54: Real_Apply(cs, index, damage, ~0ull, &pos, &dir, 0, 0, 0, 0) with t_self_damage set), so health, events and sync are the
// game's. The stock ApplyDamageAndNotify is called directly (its trampoline), not through the pass-through entry, so no hit context is recorded;
// the damage pass-through reads g_selfCostCall and gives the cost no reduction, boost or cheat death (process_damage_pass_entry.h).
//
// The damageable system (`this`) is the one the apply path last ran on (nevr_combat::binding_apply_damage_pass::g_last_system): the system is one object, and the
// apply path is where the server sees it (the shooter lookup relies on the same `t_apply.cs == self`). INFERRED: one damageable system exists at a
// time, and it belongs to the match's level. The safeguard against a stale pointer is in combat.cpp, not here: overcharge_cutover::TickSelfCost
// clears the noted system whenever the net game is not in a match (NetGameInGame), so no tick reads a system from a level that ended. The guard does
// not make an arbitrary pointer safe: it cannot tell a freed system from a live one, and a system freed between the apply that noted it and a tick's
// read would be a use after free (debt: the system's lifetime is the game's, and it is not read from the binary). No read and no apply is made
// outside g_guard_run: with no guard or no stock function the step does nothing and reports the fault (SelfCostStep::kFaulted).
//
// The pools: row+0x1c is the first pool, spent first, and row+0x20 the second, whose end is death (process_damage_server_targets.h item 4, read from
// ProcessDamageServer). HealServer, read separately (echovr.exe 0x140cecc40, revault_disassemble), fills row+0x20 up to stats+0x24 first and spills the
// rest into row+0x1c up to stats+0x20: two functions that agree on which pool is the one a death ends. RowVitals maps them to the rule's shield (first)
// and health (second); the game's own names for them are not established.
//
// This header includes no Windows header.
#pragma once

#include <cstdint>
#include <cstring>

#include "combat/overcharge/self_cost.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"

namespace nevr_combat::binding_self_cost {

namespace oc = nevr_combat::overcharge;

// Cat's Real_Apply zero vectors: float[4], 16-byte aligned (heisthecat31/EchoCombat, plugin/powerboost.cpp at c3ff4b54).
inline constexpr std::size_t kSelfCostVectorFloats = 4;
inline constexpr std::size_t kSelfCostVectorAlign = 16;

// One tick's work, run inside the guard.
struct StepCall {
  void* system;
  std::uint32_t damageable;
  oc::SelfCostStep result;
};

inline void RunStep(void* ctx) {
  auto* call = static_cast<StepCall*>(ctx);
  const auto* object = static_cast<const std::uint8_t*>(call->system);
  const std::uint8_t* rows = nullptr;
  const std::uint8_t* handleTable = nullptr;
  std::memcpy(&rows, object + nevr_combat_overcharge::kThisRows, sizeof rows);
  std::memcpy(&handleTable, object + nevr_combat_overcharge::kThisHandleTable, sizeof handleTable);
  const oc::Vitals vitals = nevr_combat::binding_process_damage_pass::RowVitals(nevr_combat::binding_process_damage_pass::RowFor(rows, handleTable, call->damageable));
  if (vitals.dead) {  // the cost ends with the use
    call->result = oc::SelfCostStep::kEnded;
    return;
  }
  call->result = oc::SelfCostStep::kApplied;
  const float damage = oc::SelfCostDamage(vitals, oc::kSelfDamagePerTick, oc::kSelfDamageLethal);
  if (damage <= 0.0f) return;
  // The damage's position and direction are zero vectors (Cat: alignas(16) float pos[4] = {}, dir[4] = {}): four floats, 16-byte aligned.
  alignas(kSelfCostVectorAlign) float position[kSelfCostVectorFloats] = {};
  alignas(kSelfCostVectorAlign) float direction[kSelfCostVectorFloats] = {};
  nevr_combat::binding_process_damage_pass::g_selfCostCall = true;
  nevr_combat::binding_apply_damage_pass::g_stock_apply(call->system, call->damageable, damage, oc::kNoShooter,
                                           static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(position)),
                                           static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(direction)), 0, 0, 0, 0);
}

// One tick for `damageable`. kApplied also when there is no damageable system to read yet (nothing has been applied since the process started): the
// cost waits for the next tick.
inline oc::SelfCostStep Step(std::uint32_t damageable) {
  void* const system = nevr_combat::binding_apply_damage_pass::g_last_system.load(std::memory_order_acquire);
  if (system == nullptr) return oc::SelfCostStep::kApplied;
  if (nevr_combat::binding_process_damage_pass::g_guard_run == nullptr || nevr_combat::binding_apply_damage_pass::g_stock_apply == nullptr) return oc::SelfCostStep::kFaulted;
  StepCall call{system, damageable, oc::SelfCostStep::kFaulted};
  const bool ran = nevr_combat::binding_process_damage_pass::g_guard_run(&RunStep, &call);
  nevr_combat::binding_process_damage_pass::g_selfCostCall = false;  // a fault inside the apply leaves no flag behind
  return ran ? call.result : oc::SelfCostStep::kFaulted;
}

}  // namespace nevr_combat::binding_self_cost
