#pragma once

// The live entry of the setter probe (local_setter_probe.h): called by the tac-mod setter's hook before the game's own
// setter runs (src/runtime/patch/equipment_refire.cpp). Test builds only (NEVR_SCENARIO_CONTROL). Reads and logs; changes nothing.

#include <cstdint>

namespace nevr_scenario_setter_probe_live {

void OnTacModSetLive(void* component, std::uint32_t handle, std::uint64_t value);

}  // namespace nevr_scenario_setter_probe_live
