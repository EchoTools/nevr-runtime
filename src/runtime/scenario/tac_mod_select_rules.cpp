#include "runtime/scenario/tac_mod_select_rules.h"

namespace nevr_scenario_tac_mod {

bool IsTacModSymbol(std::uint64_t symbol) {
  return symbol == kUmbralVeil || symbol == kPoint || symbol == kOvercharge;
}

std::string RefusalFor(std::uint64_t symbol, std::uint64_t component, std::uint32_t index) {
  if (!IsTacModSymbol(symbol)) return "the symbol is not a tac mod (UMBRAL VEIL, POINT or OVERCHARGE)";
  if (component == 0) {
    return "no readable local player's record: EquipInit has not run for this player, or this machine has no "
           "player in its component";
  }
  if (index == kNoPlayerIndex) return "this machine has no player in that equipment component (its index is FFFFh)";
  return "";
}

}  // namespace nevr_scenario_tac_mod
