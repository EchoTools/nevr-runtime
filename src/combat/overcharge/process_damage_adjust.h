#pragma once
// The OVERCHARGE adjustment of one ProcessDamageServer call (PC 0x140D29770, row R1 of the combat port), applied before the stock function
// runs. Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Damage, in Cat's order. The
// boosted shooter's bonus comes first, then the target's damage reduction, then cheat death: a hit that would kill a held target leaves
// it at kHealthFloor. A self-cost tick is never adjusted (Cat's t_self_damage).
//
// Pure: it takes the target's vitals and the rules, and reads nothing from the game. The binding reads the vitals from the damageable's
// row (runtime/combat/bindings/process_damage_pass_entry.h) and passes them in.
#include <cstdint>

#include "combat/overcharge/overcharge_rules.h"

namespace nevr_combat::overcharge {

// The inputs of one call that the adjustment reads.
struct DamageCall {
  std::uint32_t damageable = 0;  // the target's handle
  float damage = 0.0f;
  bool selfCost = false;         // OVERCHARGE's own cost tick (Cat's t_self_damage): not adjusted
  bool shooterBoosted = false;   // the hit's shooter has an open use (ShooterBoosted, shooter_slot.h); false outside ApplyDamage
  bool gun = false;              // a gun hit (Cat's t_gun)
  int bodyPart = 0;              // Cat's t_part
};

// Permille is thousandths: 1000 permille is one whole.
inline constexpr float kPermillePerUnit = 1000.0f;

// The damage the stock function receives for this call.
inline float AdjustedDamage(const OverchargeRules& rules, const DamageCall& call, const Vitals& target, std::uint64_t nowMs) {
  if (call.selfCost) return call.damage;
  float damage = ShooterBonusDamage(call.damage, call.shooterBoosted, call.gun, call.bodyPart);
  const std::uint32_t permille = rules.DamageReductionPermille(call.damageable, nowMs);
  if (permille != 0) damage *= 1.0f - static_cast<float>(permille) / kPermillePerUnit;
  return CheatDeathDamage(target, damage, rules.CheatDeathHoldsFor(call.damageable, nowMs));
}

// The body the binding runs: `readVitals()` gives the target's vitals (the binding's edge), and `stock(adjusted)` runs the game's function
// with the adjusted damage (the binding's other edge).
template <typename ReadVitals, typename Stock>
void ProcessDamagePassThrough(const OverchargeRules& rules, std::uint64_t nowMs, const DamageCall& call, ReadVitals readVitals,
                              Stock stock) {
  stock(AdjustedDamage(rules, call, readVitals(), nowMs));
}

}  // namespace nevr_combat::overcharge
