// The PC binding of EquipInit (seam S52, B1, #2876): the port's observer, src/combat/equipment/equip_init.cpp, is compiled into
// nevr_runtime as the one owner of the game's EquipInit at 0xCF5E60 (ADR 0039). combat.cpp installs it (equip_init_bind::Install)
// before the combat net starts, with the tac pick's observer as the sink (runtime/combat/tac_pick.h). nevr_runtime_binding lists
// a source from this directory only, so this translation unit includes the observer's source whole.
#include "combat/equipment/equip_init.cpp"

#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/tac_pick.h"

namespace nevr_combat::equip_init_bind {
namespace {
bool g_bound = false;   // the detour is in place (Install sets it, Remove clears it)
}  // namespace

bool Install(std::uintptr_t gameBase) {
    if (g_bound) return true;
    g_bound = nevr_combat_equipment::equip_init::Install(gameBase, &tac_pick::EquipInitObserved);
    return g_bound;
}

bool Bound() { return g_bound; }

bool Remove() {
    g_bound = !nevr_combat_equipment::equip_init::Remove();
    return !g_bound;
}

}  // namespace nevr_combat::equip_init_bind
