#pragma once

// The scenario op `damage` on the PC dedicated server (test builds only: the mingw-scenario preset). The rules, what was read in the
// disassembly and its grades are scenario/damage_op_rules.h; this is the edge that supplies the game's damageable system, the shooter
// lookup's edges and the call to ProcessDamageServer, and writes the op's record.

#include <string>

#include <nlohmann/json.hpp>

#include "runtime/scenario/damage_op_rules.h"

namespace nevr_scenario_damage {

/// The control endpoint's frame queue. Applies `request`, writes one Info record (applied) or one Warning record (refused), and returns ""
/// with `reply` set, or the refusal's error text; `refusal` is set either way. Drained on a thread other than the game loop, it reads
/// nothing, writes no record and answers kNotGameThread, so the endpoint queues the request again (scenario_control.cpp).
std::string DamageForTest(const Request& request, nlohmann::json* reply, Refusal* refusal);

}  // namespace nevr_scenario_damage
