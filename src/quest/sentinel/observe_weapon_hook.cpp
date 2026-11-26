// Built with -fno-exceptions (callback_thunk.h refuses otherwise). What the hooks count and why: observe_weapon_hook.h.
#include "quest/sentinel/observe_weapon_hook.h"

#include <atomic>
#include <cstdint>

#include "callback_thunk.h"
#include "hook_install.h"
#include "quest/combat/dronekill_targets.h"
#include "quest/combat/dronemuzzle_targets.h"
#include "quest/sentinel/pinned_targets.h"

namespace nevr_quest::observe_weapon {
namespace {

// The two pins are combat's (dronemuzzle_targets.h: FireBullet; dronekill_targets.h: FireBulletLocal), so the slot and the function
// have one home, and combat's pinned tests (bullet_velocity_guard_pinned_test, the dronekill pins) check them against the real file.
constexpr std::uint64_t kBulletSlot = combat::dronemuzzle::kPins.fireSlot;
constexpr std::uint64_t kBulletFn = combat::dronemuzzle::kPins.fireFn;
constexpr std::uint64_t kLocalSlot = combat::dronekill::kPins.fireSlot;
constexpr std::uint64_t kLocalFn = combat::dronekill::kPins.fireFn;

// The owner's name on a chain refusal (ADR 0034): a counting hook is a chain member, never an owner of the behaviour.
constexpr const char* kBulletOwner = "observe_weapon_fire_bullet";
constexpr const char* kLocalOwner = "observe_weapon_fire_bullet_local";

struct FireBulletTag {};
struct FireBulletLocalTag {};
using FireBulletThunk = sentinel::CallbackThunk<FireBulletTag, FireBulletSig>;
using FireBulletLocalThunk = sentinel::CallbackThunk<FireBulletLocalTag, FireBulletLocalSig>;

// One relaxed increment each, after the original has run, and nothing else on the call path.
std::atomic<std::uint64_t> g_fireBullet{0};
std::atomic<std::uint64_t> g_fireBulletLocal{0};

std::uint64_t OnFireBullet(FireBulletThunk::Fn original, std::uint8_t* bcs, std::uint64_t handle, const void* gun, float damage,
                           const void* quat, const void* vel, std::uint64_t remote, std::uint64_t flag) noexcept {
  const std::uint64_t result = original(bcs, handle, gun, damage, quat, vel, remote, flag);
  g_fireBullet.fetch_add(1, std::memory_order_relaxed);
  return result;
}

void OnFireBulletLocal(FireBulletLocalThunk::Fn original, void* self, std::uint32_t handle, C3Vector vel, std::uint32_t flag) noexcept {
  original(self, handle, vel, flag);
  g_fireBulletLocal.fetch_add(1, std::memory_order_relaxed);
}

NEVR_HOOK_RECORD(kFireBulletHook, FireBulletThunk, &OnFireBullet);
NEVR_HOOK_RECORD(kFireBulletLocalHook, FireBulletLocalThunk, &OnFireBulletLocal);

// One handle per hook: the budget (hook_budget.h) counts these two declarations.
sentinel::GotHook g_fireBulletHook;
sentinel::GotHook g_fireBulletLocalHook;

// The identity pin, in one place. A BasePin is the module and the build ID the pins above are valid for. STORE is the patched libr15 an
// observe APK carries (ADR 0021): its build ID is the tree's LibR15PatchedBuildId. The reference base (final-1116) is not pinned here:
// its slots and function addresses are not read yet (asked of giveyouup). A second base is one more function beside StorePin and one
// more argument at the call in InstallHooks; the hook bodies do not change.
struct BasePin {
  const char* module;
  const char* buildId;
};

BasePin StorePin() noexcept { return BasePin{sentinel::pinned::kLibR15, sentinel::pinned::LibR15PatchedBuildId()}; }

// The slot as a manager target: the pinned JUMP_SLOT of the base's module, the function the slot must hold (base + the pinned ELF
// address), and the owner's name. ServiceSide, as perf_probe_hook.cpp's targets are: the counts install on the pinned service-only file too.
sentinel::GotTarget Target(const BasePin& pin, const char* symbol, std::uint64_t slot, std::uintptr_t base, std::uint64_t fn,
                           const char* owner) {
  sentinel::GotTarget target(pin.module, symbol, sentinel::RelocKind::kJumpSlot, pin.buildId, slot);
  target.expectedOriginal = reinterpret_cast<const void*>(base + fn);
  return target.ServiceSide().Owned(owner);
}

template <typename Thunk>
sentinel::GotStatus InstallOne(sentinel::GotHook& hook, const sentinel::HookRecord<Thunk>& record, const sentinel::GotTarget& target,
                               sentinel::ImageLookup lookup) noexcept {
  Thunk::Arm(record);
  const sentinel::GotStatus status = sentinel::InstallThunk<Thunk>(hook, target, lookup);
  if (status != sentinel::GotStatus::kOk) Thunk::Disarm();
  return status;
}

}  // namespace

InstallResult InstallHooks(sentinel::ImageLookup lookup) noexcept {
  InstallResult out;
  out.fireBulletSlot = kBulletSlot;
  out.fireBulletLocalSlot = kLocalSlot;
  const BasePin pin = StorePin();
  sentinel::ElfImage image;
  if (!lookup(pin.module, &image)) return out;  // both statuses stay kModuleNotLoaded: nothing is written
  out.libraryFound = true;
  out.fireBullet = InstallOne(g_fireBulletHook, kFireBulletHook,
                              Target(pin, combat::dronemuzzle::kFireSymbol, kBulletSlot, image.base, kBulletFn, kBulletOwner), lookup);
  out.fireBulletLocal = InstallOne(g_fireBulletLocalHook, kFireBulletLocalHook,
                                   Target(pin, combat::dronekill::kFireSymbol, kLocalSlot, image.base, kLocalFn, kLocalOwner), lookup);
  return out;
}

Counts TakeCounts() noexcept {
  Counts counts;
  counts.fireBullet = g_fireBullet.exchange(0, std::memory_order_relaxed);
  counts.fireBulletLocal = g_fireBulletLocal.exchange(0, std::memory_order_relaxed);
  return counts;
}

void ResetForTest() noexcept {
  g_fireBulletHook.Forget();
  g_fireBulletLocalHook.Forget();
  FireBulletThunk::Reset();
  FireBulletLocalThunk::Reset();
  g_fireBullet.store(0, std::memory_order_relaxed);
  g_fireBulletLocal.store(0, std::memory_order_relaxed);
}

}  // namespace nevr_quest::observe_weapon
