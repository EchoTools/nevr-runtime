// PC binding of the equipment station's icon-grid rows (src/runtime/combat/station_cells.cpp, Register): the count hook and the
// position hook. The rows are the old registration's values as data; the detours, the trampolines and the install stay in the old
// file until step B (the S7 cutover), which installs these rows and removes the old file. Nothing calls this: it is inert. The
// decision is a copy in src/combat/station (station_cells_rules.h); the game addresses are in station_cells_targets.h, and the
// binding's test compares every value with the old header's (src/combat/station/tests/station_cells_binding_test.cpp).
// ADR 0050 section 10: the binding includes its body's headers at global scope, then defines its own namespace.
#include <cstddef>
#include <cstdint>

#include "combat/station/station_cells_targets.h"

namespace binding_station_cells {

// The row shape of the script hook table (runtime/hook/script_hooks.h `Hook`), without the detour and the trampoline.
struct Row {
  std::uint64_t script;
  std::uint32_t rva;
  const std::uint8_t* expected;  // the bytes at the function the detour was written against
  std::size_t expected_len;
  const char* name;
};

namespace targets = nevr_combat::station_cells_targets;

inline constexpr Row kRows[] = {
    {targets::kScript, targets::kCountRva, targets::kCountPrologue, sizeof targets::kCountPrologue,
     "station cells: every cell of a published grid"},
    {targets::kScript, targets::kPositionRva, targets::kPositionPrologue, sizeof targets::kPositionPrologue,
     "station cells: cells past the published count off the canvas"},
};

}  // namespace binding_station_cells
