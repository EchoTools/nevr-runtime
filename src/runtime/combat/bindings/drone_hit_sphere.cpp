// The PC binding of the drone's server hit sphere (seam D6; he_is_the_cat's dronefix.cpp DroneHitsDue; inventory row K). The rule is
// src/combat/drone/drone_hit_sphere_rules.h. This file holds an adapter for the one game call the sphere makes, BULLET_DAMAGE, and the
// install gate over the callees this binding carries.
//
// Inert: nothing in the tree calls this adapter or sets g_bullet_damage. The hit sphere that runs is bindings/drone_observers.cpp
// (DroneHitsDue, from the follow update's frame work on a server), which takes its decisions from the same rules header and calls
// BULLET_DAMAGE through its own pointer, after checking the function's bytes (drone_observer_targets.h kBulletDamagePrologue).
//
// What BULLET_DAMAGE is: ReVault node 100895245 (echovr.exe 0x140cc02f0, 404 bytes, grade M).
// RCX is the bullet component system (it reads [RCX+0xc8], the handle table, and [RCX+0xf8], the records, with the
// stride 0x298 the hit sphere reads), DX's low 16 bits index it, and XMM0 returns the record's +0xc0 float on three
// paths: (a) the bullet's gun reference (+0x60) is invalid: a warning is written and the float is returned with no
// factor; (b) the gun's quantizer entry at +0x88 is -1: the float times the constant at 0x1416CCEF8 (1.0f); (c) otherwise
// the float times the gun's curve (+0xe0) at the distance between the bullet record's position (+0xf8, +0xfc, +0x100)
// and the position get returns for the bullet's own transform (+0x30, +0x38).
// Debt (ledger B008 7av): that +0xc0 is the bullet's damage is INFERRED, not shown. FireBullet stores its 4th argument
// at the same +0xc0 (0x140ce208b); a ReVault comment there reads it as the speed. The live run checks the drone's hit
// damage. NOT CHECKED in node 100895245: the class that owns IsValid's virtual call (+0x1c8), CNodeRef::Lock past its
// first 40 instructions, and get's linked-path walk.
//
// Not in this file: the caller's reads (the bullet records, the drone poses, the team system, the damage records) and the death call
// (the damageable's death routine, RVA 0xccf3a0, behaviour G's hook, his dronefix.cpp). The rule takes their values; the caller makes
// the death call when the rule reports kHitDied.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "combat/drone/drone_hit_sphere_rules.h"

namespace nevr_combat::binding_drone_hit_sphere {

// ---- the one game call ------------------------------------------------------------------------------------------------------
// BULLET_DAMAGE, RVA 0xcc02f0 (VA 0x140cc02f0; ReVault node 100895245). Its signature, read from the PC binary by
// nevr-giveyouup (ledger B008 7av): RCX is a component pool; RDX is a component index, of which only the low 16 bits are read; the
// result is a float in XMM0. R8, R9 and the stack are unused.
inline constexpr std::uint64_t kBulletDamageRva = 0xcc02f0ull;
// The game reads RDX's low 16 bits, so the adapter passes exactly those.
inline constexpr std::uint64_t kComponentIndexMask = 0xffffull;

using BulletDamageFn = float (*)(const void* pool, std::uint64_t index);
// The function pointer. The cutover sets it from the resolved address; null until then, so every adapter does nothing.
inline BulletDamageFn g_bullet_damage = nullptr;

// The call as the binding makes it: the handle's low 16 bits are the component index, nothing above them.
inline std::optional<float> BulletDamageOf(const void* pool, std::uint32_t handle) {
  if (g_bullet_damage == nullptr) {
    return std::nullopt;
  }
  return g_bullet_damage(pool, static_cast<std::uint64_t>(handle) & kComponentIndexMask);
}

// ---- the install gate -------------------------------------------------------------------------------------------------------
// The callees this binding makes, each with its address and whether its ABI is established. The install gate refuses while any
// entry is not established.
struct UnestablishedCallee {
  const char* what;
  std::uint64_t rva;
  const char* reason;
  bool established;
};
inline constexpr std::size_t kUnestablishedCalleeCount = 1;
inline constexpr std::array<UnestablishedCallee, kUnestablishedCalleeCount> kUnestablishedCallees = {{
    {"BULLET_DAMAGE: the signature (pool, 16-bit index, float)", kBulletDamageRva,
     "the signature is read from the PC binary (nevr-giveyouup, ledger B008 7av). The pool's identity and the meaning of the float "
     "are debt, not callees.",
     true},
}};

template <std::size_t N>
constexpr bool AllEstablished(const std::array<UnestablishedCallee, N>& callees) {
  for (const UnestablishedCallee& callee : callees) {
    if (!callee.established) {
      return false;
    }
  }
  return true;
}

// The install gate over a table: refuses while any entry is not established.
template <std::size_t N>
inline bool CheckInstall(const std::array<UnestablishedCallee, N>& callees) {
  return AllEstablished(callees);
}

// The install gate over the binding's own table.
inline bool CheckInstall() { return CheckInstall(kUnestablishedCallees); }

// One bullet's hit on one drone, through the adapter. nullopt while the call is not bound: no damage is known, so none is taken.
inline std::optional<nevr_drone_hit::HitOutcome> HitFromBullet(const void* pool, std::uint32_t handle, std::uint8_t record_flags,
                                                              float health) {
  const std::optional<float> damage = BulletDamageOf(pool, handle);
  if (!damage) {
    return std::nullopt;
  }
  return nevr_drone_hit::TakeHit(record_flags, health, *damage);
}

}  // namespace nevr_combat::binding_drone_hit_sphere
