// The PC binding of the heal-bubble activation (docs/adr/0050-combat-message-schema.md section 10; ADR 0039 decision 5): the observer,
// src/combat/medigun/heal_bubble_activate.cpp, is compiled into nevr_runtime as the one owner of the game's activation at 0xCA5710.
// combat.cpp installs it on a client when OVERCHARGE starts, with the OVERCHARGE use as the sink and the tac pick's local index as the
// player test. nevr_runtime_binding lists a source from this directory only, so this translation unit includes the observer's source whole.
#include "combat/medigun/heal_bubble_activate.cpp"

#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/local_equip.h"

namespace nevr_combat::heal_bubble_activate_bind {
namespace {
bool g_bound = false;  // the detour is in place (Install sets it, Remove clears it)

// This machine's player index in the equipment system the pick kept (cs+0x130, runtime/combat/tac_pick.cpp); no player until EquipInit ran.
std::uint32_t LocalIndex() noexcept { return tac_pick::LocalEquipIndex(); }
}  // namespace

bool Install(std::uintptr_t gameBase, nevr_combat_medigun::heal_bubble_activate::UseSink sink) {
  if (g_bound) return true;
  g_bound = nevr_combat_medigun::heal_bubble_activate::Install(gameBase, sink, &LocalIndex);
  return g_bound;
}

bool Bound() { return g_bound; }

bool Remove() {
  g_bound = !nevr_combat_medigun::heal_bubble_activate::Remove();
  return !g_bound;
}

}  // namespace nevr_combat::heal_bubble_activate_bind
