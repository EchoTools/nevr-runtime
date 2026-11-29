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

#include "combat/overcharge/process_damage_adjust.h"
#include "combat/overcharge/process_damage_server_targets.h"

namespace binding_process_damage_pass {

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

// The handle's index is its low 16 bits (Cat's `& 0xffff`, powerboost.cpp Hooked_Damage).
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
  nevr_combat::overcharge::ProcessDamagePassThrough(
      *g_rules, g_now_ms(), call, [row] { return RowVitals(row); },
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

}  // namespace binding_process_damage_pass
