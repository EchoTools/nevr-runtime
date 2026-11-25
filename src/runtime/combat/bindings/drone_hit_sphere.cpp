// The PC binding of the drone's server hit sphere (seam D6; dronefix.cpp DroneHitsDue :1437-1567; inventory row K). The rule is
// src/combat/drone/drone_hit_sphere_rules.h. This file holds what the PC build supplies to it: the one game call the sphere makes,
// BULLET_DAMAGE, through its adapter, and the install gate over the callees this binding carries.
//
// Inert: nothing in the tree calls this binding or sets g_bullet_damage. The cutover seam that installs the drone's per-frame driver
// sets g_bullet_damage from the resolved address, and calls CheckInstall first. Until then the adapter returns nothing.
//
// Debt, kept outside the gate table (ledger B008 7av): the signature of BULLET_DAMAGE is read; two things are not. The pool that
// RCX names is not yet shown to be the bullet system's own pool (the one whose +0xC8 index table dronefix.cpp reads), and the float
// that XMM0 returns is not yet shown to be the bullet's damage. The live run checks the drone's hit damage.
//
// Not in this file: the caller's reads (the bullet records, the drone poses, the team system, the damage records) and the death call
// (the damageable's death routine, RVA 0xccf3a0, behaviour G's hook, dronefix.cpp:1560). The rule takes their values; the caller makes
// the death call when the rule reports kHitDied.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "combat/drone/drone_hit_sphere_rules.h"

namespace binding_drone_hit_sphere {

// ---- the one game call ------------------------------------------------------------------------------------------------------
// BULLET_DAMAGE, RVA 0xcc02f0 (VA 0x140cc02f0; dronefix.cpp:1387 holds the same RVA). Its signature, read from the PC binary by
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

}  // namespace binding_drone_hit_sphere
