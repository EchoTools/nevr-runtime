#pragma once
// The entry of the equipment station's icon-grid binding (station_cells.cpp): the registration of its two script hooks. This header includes
// no Windows header, so the binding, its native tests and combat.cpp can all see it.

namespace nevr_combat::binding_station_cells {

// Registers the count hook and the position hook with the script hook table, once. The rows install when the station's script loads. The
// cell counts they read are nevr_combat::station_cells_rules::GameCellCounts().
void Register();

#ifdef NEVR_TEST_HOOKS
void ResetForTest();
#endif

}  // namespace nevr_combat::binding_station_cells
