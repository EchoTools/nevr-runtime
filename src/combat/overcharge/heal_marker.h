#pragma once
// This client's own OVERCHARGE use: the state a link reads (the cone's LinkMarker) and the record a use writes. It held Cat's marker
// route too (DecideHeal, the declined count) until that route was deleted with defect 4; nothing in this tree produced a marker
// (reports/overcharge-use-source.md). What is left is the record the Cat-free producer will fill and the cone reads today, empty,
// so the cone links nothing.
#include <cstdint>
#include <optional>

#include "combat/overcharge/overcharge_rules.h"
#include "runtime/patch/powerboost_rules.h"

namespace nevr_combat::overcharge {

// The index a heal carries is 16 bits (EC's `index & 0xffff`); the damageable is that index.
inline constexpr std::uint32_t kDamageableMask = 0xffffu;

// ---- this client's own use (EC's g_used_at, g_self_index, g_boosted_until and g_dr_*)

struct ClientUse {
  nevr_powerboost::UseState use{0, 0, 0, false};   // usedAt 0: this client has used nothing; read by LinkMarker
  std::uintptr_t dcs = 0;                          // the damageable system the use was made in (EC's g_self_cs)
  std::uint32_t damageable = 0;                    // the user's own damageable: the damage boost is for it
  std::uint64_t boostedUntilMs = 0;                // the client's damage boost runs to here (EC's g_boosted_until)
};

// The client's use at nowMs in the damageable system dcs: the use state a link marker reads, the damageable it names, and the
// boost's end.
inline void RecordClientUse(ClientUse& s, const OverchargeUse& use, std::uint64_t nowMs, std::uintptr_t dcs) {
  s.use = nevr_powerboost::UseState{nowMs, use.drPermille, use.seconds, use.rez};
  s.dcs = dcs;
  s.damageable = use.damageable;
  s.boostedUntilMs = nowMs + static_cast<std::uint64_t>(use.seconds) * kMsPerSecond;
}

}  // namespace nevr_combat::overcharge
