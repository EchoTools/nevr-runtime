#pragma once

// The scenario's tac-mod selection op (#2875, brief 20, B1 harness). Test builds only (NEVR_SCENARIO_CONTROL).

#include <cstdint>
#include <string>

namespace nevr_scenario_tac_mod_select {

/// Sets the local player's tac mod slot to `symbol` by the game's own slot setter, through the equipment refire hook
/// that the release line installs on it (its prologue was checked before the hook went in). Runs on the game thread
/// (OnFrame).
/// Returns "" when the setter was called, else why not. One Info line names the call; nothing per frame.
std::string SelectForTest(std::uint64_t symbol);

}  // namespace nevr_scenario_tac_mod_select
