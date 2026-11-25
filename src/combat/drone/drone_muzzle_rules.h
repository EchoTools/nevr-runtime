// drone_muzzle_rules.h: the decision a drone's shot makes before the proven FireBulletLocal body runs (seam S-DRONE, the DroneFix
// defect). The body (fire_bullet_local.cpp) is proven and kept byte for byte (ADR 0050 section 10), so the gate lives here and
// the binding that calls the body consults it first. Pure: no game memory is read and nothing is logged; the caller reads the
// slot and asks the pool, and hands these functions the two facts.
//
// The defect this gate closes, two shapes:
//   - a drone shot with no muzzle handle would run the body with a spawn at the origin (0,0,0). A muzzle handle's slot is
//     0xffff for none (SCompactPoolHandle; the body's own comment in fire_bullet_local.cpp).
//   - a drone shot with an empty pool would run the body into its "No available bullets of type '%s'; add more to their
//     pool" report (fire_bullet_local.cpp, its "No available bullets" branch). That message is the player's ammo message; a drone's shot is not the
//     player's ammo, so a refusal here is silent (the caller's Debug record), not the report.
// Both refusals skip the body. The body is never called with either fact missing.
#pragma once

#include <cstdint>

namespace nevr_drone_muzzle {

// What the binding does with a drone shot. kSpawn runs the body; the two refusals do not.
enum class Verdict : std::uint8_t { kSpawn, kRefuseNoMuzzle, kRefuseNoPooledActor };

// SCompactPoolHandle's slot is 0xffff when there is no slot (the body's own comment on it, in fire_bullet_local.cpp).
inline constexpr std::uint16_t kNoSlot = 0xffff;

constexpr bool MuzzleHandleValid(std::uint16_t slot) { return slot != kNoSlot; }

// The muzzle is checked first: a shot with no spawn point has nothing to spawn, whatever the pool holds.
constexpr Verdict DecideDroneShot(bool muzzle_valid, bool pool_has_actor) {
  if (!muzzle_valid) return Verdict::kRefuseNoMuzzle;
  if (!pool_has_actor) return Verdict::kRefuseNoPooledActor;
  return Verdict::kSpawn;
}

// True when the binding runs the body for this verdict.
constexpr bool CallsBody(Verdict verdict) { return verdict == Verdict::kSpawn; }

}  // namespace nevr_drone_muzzle
