#pragma once
// The pass-through of ApplyDamageAndNotify (PC 0x140CC10B0, the apply path that calls ProcessDamageServer). The install
// (apply_damage_pass_install.cpp) attaches ApplyDamageAndNotifyPassThroughEntry once the 13 pinned prologue bytes match. The entry records
// the hit's context on this thread for the duration of the stock call, so the damage pass-through (process_damage_pass_entry.h) can read the
// shooter, the key and the table selector of the hit it is adjusting. It changes no damage itself.
//
// The fields are read from the stock function at echovr.exe 0x140CC10B0 (ApplyDamageAndNotify, read in the disassembly; the reconstruction
// is not yet proven). Its 4th argument is the shooter handle: it is passed as R8 to ComputeDamageMultiplier (0x140CB2C90), which passes
// it to DamageBuff (0x140CC0490); DamageBuff answers 1.0 when it is -1. Its 8th argument is passed to ComputeDamageMultiplier, which passes it to
// LookupDamageMultiplier (0x140CC0720) with a table. Its 7th argument, as a byte, selects a damage table in the stock function itself
// (0x140CC1211 to 0x140CC125B) and is also passed to ComputeDamageMultiplier. The save-and-restore shape is Ported from he_is_the_cat's
// plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54), credited as AGENTS.md requires; the meaning of each field is not taken from
// that file.
//
// This header includes no Windows header. The entry passes the stock function's ten arguments on unchanged. The reconstruction reads
// eight of the ten: the four register arguments and the stack arguments a5 to a8. a9 and a10 are passed on unread.
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/overcharge/shooter_slot.h"
#include "combat/overcharge/process_damage_server_targets.h"
#include "runtime/combat/bindings/pass_through_slot.h"

namespace nevr_combat::binding_apply_damage_pass {

// The stock ApplyDamageAndNotify: (the damageable system, the handle, the damage, the shooter, and the stack arguments a5 to a10). The
// reconstruction reads a5 to a8 only. Its trampoline is what the install writes.
using StockApplyFn = void (*)(void* cs, std::uint64_t handle, float damage, std::uint64_t shooter, std::uint64_t a5, std::uint64_t a6,
                              std::uint64_t a7, std::uint64_t a8, std::uint64_t a9, std::uint64_t a10);

// The hit's context on this thread: the stock call's shooter, a8 and a7. Set only while the stock call runs. The field names gun and part
// are the names the consumers use; they are not established as a gun and a body part (see the field comments).
struct ApplyContext {
  bool inApply = false;
  std::uint64_t shooter = nevr_combat::overcharge::kNoShooter;  // the stock call's 4th argument, the shooter handle; kNoShooter when unknown
  std::uint64_t gun = 0;                                        // the stock call's 8th argument, the key LookupDamageMultiplier combines
                                                                // with a table (0x140CC0720); 0 until an apply sets it
  int part = -1;                                                // the stock call's 7th argument, low byte: the damage table selector
                                                                // (0x140CC1211); -1 outside an apply
  // The damageable system the apply is for (the stock function's cs). A reader trusts the context only for a call on this same system, so
  // a context left by an apply that never returned (a fault that skipped the restore) cannot be read as the current hit's.
  void* cs = nullptr;
};

// The stock function, null until the install publishes it.
inline StockApplyFn g_stock_apply = nullptr;

// The damageable system (`cs`) the apply path last ran on. The self-cost step (self_cost_pass.h) damages its user through this system: the server
// sees the system here, on every hit. Null until the first apply.
inline std::atomic<void*> g_last_system{nullptr};

// The thread's context, one per thread so an apply on another thread never reads this hit's context.
inline thread_local ApplyContext t_apply{};

inline constexpr const char* kApplyHookName = "ApplyDamageAndNotify pass-through";

// The entry the install attaches. It records the context for the stock call and restores the previous one after it, so a nested apply
// leaves its outer hit's context as it was.
inline void ApplyDamageAndNotifyPassThroughEntry(void* cs, std::uint64_t handle, float damage, std::uint64_t shooter, std::uint64_t a5,
                                                 std::uint64_t a6, std::uint64_t a7, std::uint64_t a8, std::uint64_t a9,
                                                 std::uint64_t a10) {
  if (g_stock_apply == nullptr) return;
  g_last_system.store(cs, std::memory_order_release);
  const ApplyContext saved = t_apply;
  t_apply = ApplyContext{true, shooter, a8, static_cast<int>(static_cast<std::uint8_t>(a7)), cs};
  g_stock_apply(cs, handle, damage, shooter, a5, a6, a7, a8, a9, a10);
  t_apply = saved;
}

// The index of the first byte of `live` that differs from the pinned 13 bytes, or their count when none does.
inline std::size_t FirstApplyPrologueDifference(const std::uint8_t* live) {
  for (std::size_t i = 0; i < nevr_combat_overcharge::kApplyPrologueBytes; ++i) {
    if (live[i] != nevr_combat_overcharge::kApplyDamageAndNotifyPrologue[i]) return i;
  }
  return nevr_combat_overcharge::kApplyPrologueBytes;
}

// Attaches the pass-through at echovr.exe's image base (apply_damage_pass_install.cpp). Returns false, with nothing attached, when the
// pinned bytes do not match or the hook does not attach; a mismatch is reported at Warning there. A second call, from any thread, returns
// true without writing.
bool InstallApplyDamageAndNotify(std::uintptr_t imageBase);

}  // namespace nevr_combat::binding_apply_damage_pass
