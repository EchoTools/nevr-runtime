#include "runtime/scenario/tac_mod_select.h"

#include <cstdint>
#include <string>

#include "abi/echovr.h"
#include "core/logging.h"
#include "runtime/combat/local_equip.h"
#include "runtime/patch/equipment_refire.h"
#include "runtime/patch/equipment_refire_rules.h"
#include "runtime/scenario/tac_mod_select_rules.h"

namespace nevr_scenario_tac_mod_select {
namespace {

// CR15NetPlayerEquipmentCS::SetAbilitySlot(this, index, item), fastcall.
using SetAbilitySlotFn = void(__fastcall *)(std::uint64_t component, std::uint32_t index, std::uint64_t item);

std::uintptr_t GameBase() { return reinterpret_cast<std::uintptr_t>(EchoVR::g_GameBaseAddress); }

}  // namespace

std::string SelectForTest(std::uint64_t symbol) {
  const std::uint64_t component = nevr_combat::tac_pick::LocalEquipComponent();
  const std::uint32_t index = nevr_combat::tac_pick::LocalEquipIndex();
  const std::string why = nevr_scenario_tac_mod::RefusalFor(symbol, component, index);
  if (!why.empty()) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.SCENARIO] tac mod selection refused: %s", why.c_str());
    return why;
  }
  // The tac mod slot's own detour must be in: its pinned body was checked before it attached (equipment_refire.cpp,
  // Matches).
  const int tacModSlot = static_cast<int>(nevr_equipment_refire::Slot::kTacMod);
  if (!nevr_equipment_refire::SlotHooked(tacModSlot)) {
    const std::string refused =
        "the equipment refire hook on the tac mod setter is not installed (its prologue check did not pass)";
    Log(EchoVR::LogLevel::Warning, "[NEVR.SCENARIO] tac mod selection refused: %s", refused.c_str());
    return refused;
  }
  auto setter = reinterpret_cast<SetAbilitySlotFn>(GameBase() + nevr_scenario_tac_mod::kSetAbilitySlotRva);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.SCENARIO] tac mod selection set symbol=0x%016llx component=0x%llx index=%u "
      "(the game's own slot setter, through its hook)",
      static_cast<unsigned long long>(symbol), static_cast<unsigned long long>(component),
      static_cast<unsigned>(index));
  setter(component, index, symbol);
  return "";
}

}  // namespace nevr_scenario_tac_mod_select
