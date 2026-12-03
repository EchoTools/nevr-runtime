// The PC binding of the cooldown-node observer (docs/adr/0050-combat-message-schema.md section 10; ADR 0039 decision 5): the observer,
// src/combat/item_use/cooldown_node_use.cpp, is compiled into nevr_runtime as the one owner of R15NetAbilityCooldownNode::Enter at 0xDD8F40.
// combat.cpp installs it on a client when the item-use relay or OVERCHARGE starts, with the node's call kept for the frame as the sink and this file's reads of the local player
// as the facts the decision needs. nevr_runtime_binding lists a source from this directory only, so this translation unit includes the
// observer's source whole, and the body's (cooldown_node_enter.cpp): the body replaces the game's Enter, the one full replacement (ADR 0038).
#include "combat/item_use/cooldown_node_use.cpp"
#include "combat/item_use/cooldown_node_enter.cpp"

#include "runtime/combat/bindings/damageable_enable_pass_entry.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/local_equip.h"
#include "runtime/combat/script_guard.h"
#include "runtime/compat/peer_message_targets.h"
#include "runtime/lifecycle/config.h"  // g_pGame
#include "runtime/lifecycle/readable_memory.h"
#include "runtime/patch/equipment_refire_rules.h"
#include "runtime/scenario/local_equip_read.h"

namespace nevr_combat::cooldown_node_bind {
namespace {
bool g_bound = false;  // the detour is in place (Install sets it, Remove clears it)

// The decision's tac mod symbols are script_guard.h's "buff", "smoke" and "point": one value each, held equal here because the rules header cannot
// include a runtime header.
static_assert(nevr_combat_item_use::cooldown_node::kPowerBoostTacMod == nevr_combat::script_guard::kBuffSymbol,
              "the rules' POWER BOOST tac mod is the buff tac mod symbol");
static_assert(nevr_combat_item_use::cooldown_node::kUmbralVeilTacMod == nevr_combat::script_guard::kSmokeSymbol,
              "the rules' UMBRAL VEIL tac mod is the smoke tac mod symbol");
static_assert(nevr_combat_item_use::cooldown_node::kPointTacMod == nevr_combat::script_guard::kPointSymbol,
              "the rules' POINT tac mod is the point tac mod symbol");

// A read that cannot fault the game and that refuses memory the process cannot read.
struct GuardedRead {
  bool operator()(std::uintptr_t address, void* out, std::size_t size) const {
    if (!nevr_crash_recovery::IsReadableMemory(reinterpret_cast<const void*>(address), size)) return false;
    return nevr_combat::contain::Contained([&] { std::memcpy(out, reinterpret_cast<const void*>(address), size); });
  }
};

// The net game: the game context's CR15NetGame* (peer_message_targets.h contextNetGame, GetNetGameFromContext 0x140113a90).
std::uintptr_t NetGame() {
  GuardedRead read;
  std::uintptr_t game = 0;
  const std::uintptr_t context = reinterpret_cast<std::uintptr_t>(g_pGame);
  if (context == 0 || !read(context + nevr_peer_message::kPcTargets.contextNetGame, &game, sizeof game)) return 0;
  return game;
}

// This machine's own player, as the game's records hold it now: its slot handle, its tac mod and its damageable handle.
nevr_combat_item_use::cooldown_node::LocalFacts ReadLocalFacts() noexcept {
  nevr_combat_item_use::cooldown_node::LocalFacts facts;
  GuardedRead read;
  std::uint32_t handle = 0;
  const std::uintptr_t game = NetGame();
  if (game != 0 && nevr_equipment_refire::LocalSlotHandle(read, game, &handle)) facts.slotHandle = handle;
  // The damageable a hit on this player carries: the game's slot lookup on the damageable system the game enabled, for the local slot. The
  // equipment index is another table's and is never taken for it (issue #2966).
  void* const system = nevr_combat::binding_damageable_enable::g_enabled_system.load(std::memory_order_acquire);
  if (system != nullptr && facts.slotHandle) {
    const std::uint32_t found = nevr_combat::binding_process_damage_pass::SlotDamageableGuarded(system, *facts.slotHandle);
    if (found != nevr_combat::overcharge::kSlotNone) facts.damageable = found;
  }
  const std::uint64_t component = tac_pick::LocalEquipComponent();
  const std::uint32_t index = tac_pick::LocalEquipIndex();
  std::uint64_t tac = 0;
  std::string why;
  if (nevr_scenario_local_equip::LocalTacMod(read, component, index, &tac, &why)) facts.tacMod = tac;
  return facts;
}
}  // namespace

bool Install(std::uintptr_t gameBase, nevr_combat_item_use::cooldown_node::UseSink sink) {
  if (g_bound) return true;
  g_bound = nevr_combat_item_use::cooldown_node::Install(gameBase, sink, &ReadLocalFacts);
  return g_bound;
}

bool Remove() {
  g_bound = !nevr_combat_item_use::cooldown_node::Remove();
  return !g_bound;
}

}  // namespace nevr_combat::cooldown_node_bind
