#pragma once
// The pass-through of ProcessDamageServer (PC 0x140D29770, the damage path of the combat port's R1). The install
// (process_damage_pass_install.cpp) attaches ProcessDamageServerPassThroughEntry once the pinned 16 prologue bytes match. The entry runs the
// OVERCHARGE adjustment (combat/overcharge/process_damage_adjust.h) and then the stock function with the adjusted damage. Option B: the stock
// function runs for every damage call, and OVERCHARGE changes the damage only of a call with an open window, a boosted shooter or a held
// target.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Damage, which reads the target's record
// and calls the real damage function with the adjusted damage.
//
// The entry reads only the component object's pointers and the layout the targets header pins (process_damage_server_targets.h). This
// header includes no Windows header, so the native tests run the entry on a fake object.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "combat/overcharge/process_damage_adjust.h"
#include "combat/overcharge/process_damage_server_targets.h"
#include "combat/overcharge/shooter_slot.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"

namespace nevr_combat::binding_process_damage_pass {

// The stock ProcessDamageServer as a function of (this, the handle, the damage, the damage type, the body part). The install writes its
// trampoline here when it attaches.
using StockProcessDamageFn = void (*)(void* self, std::uint64_t hdamage, float damage, std::uint64_t dmgtype, std::uint64_t bodypart);

using NowMsFn = std::uint64_t (*)();

// Set by the cutover. The stock function is null until the install publishes it. The rules and the clock are null until the cutover sets
// them: with no rules, a call runs stock with its damage unchanged.
inline StockProcessDamageFn g_stock = nullptr;
inline nevr_combat::overcharge::OverchargeRules* g_rules = nullptr;
inline NowMsFn g_now_ms = nullptr;

// True while the call is OVERCHARGE's own self-cost tick (Cat's t_self_damage). The self-cost binding sets it around its call.
inline thread_local bool g_selfCostCall = false;

// The handle's index is its low 16 bits (Cat's `& 0xffff` in Hooked_Damage, plugin/powerboost.cpp at c3ff4b54).
inline constexpr std::uint32_t kHandleIndexMask = 0xffffu;

// The name the install's hook is recorded under (HookGuard) and reported by.
inline constexpr const char* kHookName = "ProcessDamageServer pass-through";

// The row of a damageable: [this+0x100] + u16 at ([this+0xd0] + (handle & 0xffff) * 4) * 0xb8. `rows` is the value of [this+0x100] and
// `handleTable` the value of [this+0xd0] (process_damage_server_targets.h, items 3 and 4).
inline const std::uint8_t* RowFor(const std::uint8_t* rows, const std::uint8_t* handleTable, std::uint32_t handle) {
  std::uint16_t index = 0;
  std::memcpy(&index, handleTable + static_cast<std::size_t>(handle & kHandleIndexMask) * nevr_combat_overcharge::kHandleStride,
              sizeof index);
  return rows + static_cast<std::size_t>(index) * nevr_combat_overcharge::kRowStride;
}

// The vitals a row holds. The first pool (row+0x1c) is Cat's shield and the second (row+0x20) is its health; flag 4 is dead, and flag 2
// (the first pool spent) is Cat's shieldDown.
inline nevr_combat::overcharge::Vitals RowVitals(const std::uint8_t* row) {
  nevr_combat::overcharge::Vitals v;
  std::memcpy(&v.shield, row + nevr_combat_overcharge::kRowFirstPool, sizeof v.shield);
  std::memcpy(&v.health, row + nevr_combat_overcharge::kRowSecondPool, sizeof v.health);
  const std::uint8_t flags = row[nevr_combat_overcharge::kRowFlags];
  v.dead = (flags & nevr_combat_overcharge::kFlagDead) != 0;
  v.shieldDown = (flags & nevr_combat_overcharge::kFlagFirstPoolSpent) != 0;
  return v;
}

// The shooter lookup's edges (Cat's ShooterSlotFn, SlotActorFn and the vtable call of SlotDamageable). Each returns false when the call was not made
// or faulted; the install sets them to guarded wrappers (process_damage_pass_install.cpp), and they stay null until then, which makes the
// shooter bonus inert.
//   g_shooter_slot(game, out, shooter)        the shooter's slot, written to *out
//   g_slot_actor(game, value, actorOut)       the actor of a slot value: the record's upper 8 bytes
//   g_find_handle(self, actor, symbol, out)   the damageable of an (actor, player symbol) through the system's virtual lookup
using ShooterSlotEdge = bool (*)(void* game, std::uint32_t* out, std::uint64_t shooter);
using SlotActorEdge = bool (*)(const std::uint8_t* game, std::uint16_t value, std::uint64_t* actorOut);
using FindHandleEdge = bool (*)(void* self, std::uint64_t actor, std::uint64_t symbol, std::uint32_t* out);
inline ShooterSlotEdge g_shooter_slot = nullptr;
inline SlotActorEdge g_slot_actor = nullptr;
inline FindHandleEdge g_find_handle = nullptr;
// The player symbol word (Cat's g_player_symbol): the value is read through this pointer when a lookup runs.
inline const std::uint64_t* g_player_symbol = nullptr;

// The apply context of the hit being adjusted (apply_damage_pass_entry.h).
using nevr_combat::binding_apply_damage_pass::t_apply;

// The guard around one whole lookup: runs fn(ctx) under fault containment and returns false when it faulted (Cat's NEVR_FAULT_TRY covers all of
// SlotDamageable). The install sets it to a Contained wrapper. Null means no lookup is made (ShooterDamageableGuarded): the lookup is never run
// unguarded.
using GuardRunEdge = bool (*)(void (*fn)(void*), void* ctx);
inline GuardRunEdge g_guard_run = nullptr;

// The damageable of the hit's shooter (Cat's Hooked_Damage lookup): the shooter's slot, then the damageable of that slot through
// SlotDamageable. Nothing is looked up outside an apply (ShooterDamageable). ShooterDamageableGuarded checks the edges and runs this under the guard.
inline std::uint32_t ShooterDamageableFor(void* self, std::uint8_t* game) {
  auto slotOf = [game](std::uint64_t shooter) -> std::optional<std::uint32_t> {
    std::uint32_t slot = nevr_combat::overcharge::kSlotNone;
    if (!g_shooter_slot(game, &slot, shooter)) return std::nullopt;
    return slot;
  };
  auto damageableOf = [self, game](std::uint32_t slot) -> std::uint32_t {
    auto actorOf = [game](std::uint16_t value) -> std::optional<std::uint64_t> {
      std::uint64_t actor = 0;
      if (!g_slot_actor(game, value, &actor)) return std::nullopt;
      return actor;
    };
    auto handleOf = [self](std::uint64_t actor, std::uint64_t symbol) -> std::optional<std::uint32_t> {
      std::uint32_t handle = 0;
      if (!g_find_handle(self, actor, symbol, &handle)) return std::nullopt;
      return handle;
    };
    return nevr_combat::overcharge::SlotDamageable(game, slot, *g_player_symbol, actorOf, handleOf);
  };
  return nevr_combat::overcharge::ShooterDamageable(t_apply.inApply && t_apply.cs == self, t_apply.shooter, slotOf, damageableOf);
}

// The lookup as one unit: the game object's pointer ([this+0xB8]), the slot table, the edges and the player symbol are all read inside it, so
// a guard around RunShooterLookup covers every read the lookup makes. A fault inside it leaves the result at kSlotNone.
struct ShooterLookupCall {
  void* self;
  std::uint32_t result;
};

inline void RunShooterLookup(void* ctx) {
  auto* call = static_cast<ShooterLookupCall*>(ctx);
  std::uint8_t* game = nullptr;
  std::memcpy(&game, static_cast<const std::uint8_t*>(call->self) + nevr_combat_overcharge::kThisGame, sizeof game);
  call->result = ShooterDamageableFor(call->self, game);
}

// The shooter's damageable for one hit, guarded. No lookup is made without the guard and every edge: the lookup never runs unguarded, so a
// later install that sets the edges without the guard gets no lookup, not an unguarded one. A fault in the lookup yields kSlotNone.
inline std::uint32_t ShooterDamageableGuarded(void* self) {
  if (g_guard_run == nullptr || g_shooter_slot == nullptr || g_slot_actor == nullptr || g_find_handle == nullptr ||
      g_player_symbol == nullptr) {
    return nevr_combat::overcharge::kSlotNone;
  }
  ShooterLookupCall call{self, nevr_combat::overcharge::kSlotNone};
  return g_guard_run(&RunShooterLookup, &call) ? call.result : nevr_combat::overcharge::kSlotNone;
}

// The damageable of one player slot, the way the game's own damage handlers reach it (0x140d12730 and 0x140cb5d50: the slot's value in the
// system's game object, that value's actor, then the damageable of (actor, player symbol) through the system's virtual find), so a hit on that
// player carries the same handle. The client uses it for its own slot (a POWER BOOST use names it, issue #2966); the server's lookups of a shot's
// target and shooter are the same chain. `slot` is the slot word, index in the low 16 bits and generation above.
struct SlotLookupCall {
  void* self;
  std::uint32_t slot;
  std::uint32_t result;
};

inline void RunSlotLookup(void* ctx) {
  auto* call = static_cast<SlotLookupCall*>(ctx);
  std::uint8_t* game = nullptr;
  std::memcpy(&game, static_cast<const std::uint8_t*>(call->self) + nevr_combat_overcharge::kThisGame, sizeof game);
  void* const self = call->self;
  auto actorOf = [game](std::uint16_t value) -> std::optional<std::uint64_t> {
    std::uint64_t actor = 0;
    if (!g_slot_actor(game, value, &actor)) return std::nullopt;
    return actor;
  };
  auto handleOf = [self](std::uint64_t actor, std::uint64_t symbol) -> std::optional<std::uint32_t> {
    std::uint32_t handle = 0;
    if (!g_find_handle(self, actor, symbol, &handle)) return std::nullopt;
    return handle;
  };
  call->result = nevr_combat::overcharge::SlotDamageable(game, call->slot, *g_player_symbol, actorOf, handleOf);
}

// The damageable of `slot` on `system` (a damageable system the game enabled), guarded like the shooter lookup: no lookup is made without the
// guard and every edge, and a fault yields kSlotNone.
inline std::uint32_t SlotDamageableGuarded(void* system, std::uint32_t slot) {
  if (system == nullptr || g_guard_run == nullptr || g_slot_actor == nullptr || g_find_handle == nullptr || g_player_symbol == nullptr) {
    return nevr_combat::overcharge::kSlotNone;
  }
  SlotLookupCall call{system, slot, nevr_combat::overcharge::kSlotNone};
  return g_guard_run(&RunSlotLookup, &call) ? call.result : nevr_combat::overcharge::kSlotNone;
}

// The entry the install attaches. `self` is the damageable system (this), `hdamage` the handle; its low 32 bits are the damageable's handle
// as the OVERCHARGE messages carry it. A call with no installed stock function does nothing: the install publishes the stock function
// before the attach, so the entry is never reached with it null.
inline void ProcessDamageServerPassThroughEntry(void* self, std::uint64_t hdamage, float damage, std::uint64_t dmgtype,
                                                std::uint64_t bodypart) {
  if (g_stock == nullptr) return;
  if (g_rules == nullptr || g_now_ms == nullptr) {
    g_stock(self, hdamage, damage, dmgtype, bodypart);
    return;
  }
  const std::uint8_t* object = static_cast<const std::uint8_t*>(self);
  const std::uint8_t* rows = nullptr;
  const std::uint8_t* handleTable = nullptr;
  std::memcpy(&rows, object + nevr_combat_overcharge::kThisRows, sizeof rows);
  std::memcpy(&handleTable, object + nevr_combat_overcharge::kThisHandleTable, sizeof handleTable);
  const std::uint32_t handle = static_cast<std::uint32_t>(hdamage);
  const std::uint8_t* row = RowFor(rows, handleTable, handle);
  nevr_combat::overcharge::DamageCall call;
  call.damageable = handle;
  call.damage = damage;
  call.selfCost = g_selfCostCall;
  const std::uint64_t now = g_now_ms();
  // Cat looks the shooter up only for a hit above zero (Hooked_Damage, damage > 0).
  const std::uint32_t shooter = damage > 0.0f ? ShooterDamageableGuarded(self) : nevr_combat::overcharge::kSlotNone;
  call.shooterBoosted = nevr_combat::overcharge::ShooterBoosted(*g_rules, shooter, now);
  // KNOWN-WRONG #2972: t_apply.gun is the stock call's 8th argument, the key LookupDamageMultiplier combines with a table (0x140CC0720),
  // not a gun flag. ShooterBonusDamage (src/combat/overcharge/overcharge_rules.h) reads call.gun as one. Same fix as bodyPart below.
  call.gun = t_apply.inApply && t_apply.cs == self && t_apply.gun != 0 && t_apply.gun != nevr_combat::overcharge::kNoShooter;
  // KNOWN-WRONG #2972: t_apply.part is the stock call's 7th argument, low byte, the damage table selector (0x140CC1211), not a body
  // part. ShooterBonusDamage (src/combat/overcharge/overcharge_rules.h) takes it as a body part. The fix changes damage numbers, so it
  // waits for row 10's tests and the ADR 0038 measurement; no behaviour changes in this commit.
  call.bodyPart = t_apply.part;
  nevr_combat::overcharge::ProcessDamagePassThrough(
      *g_rules, now, call, [row] { return RowVitals(row); },
      [self, hdamage, dmgtype, bodypart](float adjusted) { g_stock(self, hdamage, adjusted, dmgtype, bodypart); });
}

// The install's order (as the heal install's, heal_server_entry.h): the pinned bytes are checked before any attach; the target is published
// into the stock slot before the attach, because a detour can run on another thread as soon as the hook is enabled; a refused attach clears
// the slot. The edges are passed in: `resolve()` gives the game's address (nullptr when it does not resolve), `matches(target)` checks the
// pinned bytes there, `attach(slot)` installs the hook through the hook manager, and `refuse(target)` reports a refusal.
template <typename Resolve, typename Matches, typename Attach, typename Refuse>
bool InstallPassThroughInto(Resolve resolve, Matches matches, Attach attach, Refuse refuse) {
  void* const target = resolve();
  if (target == nullptr || !matches(target)) {
    refuse(target);
    return false;
  }
  g_stock = reinterpret_cast<StockProcessDamageFn>(target);
  if (!attach(&g_stock, kHookName)) {
    g_stock = nullptr;
    return false;
  }
  return true;
}

// The index of the first byte of `live` that differs from the pinned prologue, or the prologue's length when none does (the refusal line
// names it, logging.md Rule 6).
inline std::size_t FirstPrologueDifference(const std::uint8_t* live) {
  for (std::size_t i = 0; i < nevr_combat_overcharge::kPrologueBytes; ++i) {
    if (live[i] != nevr_combat_overcharge::kProcessDamageServerPrologue[i]) return i;
  }
  return nevr_combat_overcharge::kPrologueBytes;
}

// Attaches the pass-through at echovr.exe's image base (process_damage_pass_install.cpp). Returns false, with nothing attached, when the
// pinned bytes do not match or the hook does not attach; a mismatch is reported at Warning there. A second call, from any thread, returns
// true without writing.
bool InstallProcessDamageServer(std::uintptr_t imageBase);

// Sets the shooter lookup's edges, with each game function checked against its pinned bytes. Call it before InstallProcessDamageServer; a
// refusal leaves the edges null (the shooter bonus is off) and says why at Warning.
bool InstallShooterLookup(std::uintptr_t imageBase);

}  // namespace nevr_combat::binding_process_damage_pass
