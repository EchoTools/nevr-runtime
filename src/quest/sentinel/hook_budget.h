/* The hook registry's budget: every GotHook and GotDataSlot handle the Quest source declares, per file.
 *
 * A handle reserves one entry of the registry (got_hook.h, kRegistryCapacity) when it installs or writes, so the handles declared in
 * the source are an upper bound on what the build can hold at once. The registry was 64 entries and nothing summed the
 * hooks against it: the crash handler's provider-library hooks (#1618) were the ones that no longer fitted, and the entry
 * they took was the matchmaking redirect's. Now the sum is a compile-time fact:
 *
 *   - the whole sum plus kGrowthHeadroom fits the registry,
 *   - the normal hooks plus the headroom fit below the critical reserve (a normal hook is refused there),
 *   - the critical hooks (the login, its prerequisites and the matchmaking redirect: the game cannot be played on the
 *     community service without them) fit the reserve, which only they may use.
 *
 * The table is checked against the source by tools/tests/test_quest_hook_budget.py: a file that declares a handle and has
 * no row, or a row whose count differs, fails there. Adding a hook is adding its handle here, and when the sum no longer
 * fits, raising kRegistryCapacity (the array costs 16 bytes an entry).
 *
 * Header only, included by got_hook.cpp so the registry itself is what the assertions guard.
 */
#pragma once

#include <cstddef>

#include "got_hook.h"

namespace sentinel {

struct HookBudgetRow {
  const char* file;       // relative to src/quest
  std::size_t handles;    // GotHook and GotDataSlot objects the file declares (an array counts its size, a macro its uses)
  std::size_t critical;   // of those, how many install with HookPriority::kCritical
};

// Room kept for what has no row yet: a hook added in the next release, a plugin's claim.
inline constexpr std::size_t kGrowthHeadroom = 32;

inline constexpr HookBudgetRow kHookBudget[] = {
    {"combat/boosterpool.cpp", 1, 0},
    {"combat/bullet_velocity_guard.cpp", 1, 0},
    {"combat/bvh.cpp", 6, 0},
    {"combat/combat_tick.cpp", 1, 0},
    {"combat/cosmetic_guards.cpp", 3, 0},
    {"combat/decals.cpp", 2, 0},
    {"combat/droneguard.cpp", 1, 0},
    {"combat/dronekill.cpp", 4, 0},
    {"combat/dronemuzzle.cpp", 2, 0},
    {"combat/ec.cpp", 8, 0},
    {"combat/equip_refire.cpp", 6, 0},
    {"combat/fxtrail.cpp", 1, 0},
    {"combat/headset_gates.cpp", 2, 0},
    {"combat/heaps.cpp", 4, 0},
    {"combat/hudmeter.cpp", 1, 0},
    {"combat/impact_sound.cpp", 2, 0},
    {"combat/instmodel.cpp", 1, 0},
    {"combat/levelname.cpp", 4, 0},
    {"combat/match_tags.cpp", 2, 0},
    {"combat/memsys.cpp", 2, 0},
    {"combat/meshstep.cpp", 1, 0},
    {"combat/music.cpp", 1, 0},
    {"combat/new_unlocks_clear.cpp", 2, 0},
    {"combat/peerclamp.cpp", 1, 0},
    {"combat/powerboost.cpp", 5, 0},
    {"combat/season.cpp", 1, 0},
    {"combat/send_guard.cpp", 1, 0},
    {"combat/stuck_scanner.cpp", 3, 0},
    {"combat/shaderstep.cpp", 1, 0},
    {"combat/shieldgamma.cpp", 1, 0},
    {"combat/sound_symbol_guard.cpp", 1, 0},
    {"combat/tablestep.cpp", 1, 0},
    {"combat/voipdrop.cpp", 1, 0},
    {"combat/wallfire.cpp", 1, 0},
    {"diag/hwdump_install.cpp", 18, 0},
    {"integration/dlopen_hook.cpp", 1, 0},
    {"integration/peer_timeout_log.cpp", 1, 0},
    {"invite/wizard_metric_hook.cpp", 1, 0},
    {"login/login_hook.cpp", 1, 1},
    {"login/login_prerequisites_install.cpp", 22, 22},
    {"plugin/input_seam_hook.cpp", 1, 0},
    {"plugin/slot_hook.cpp", 8, 0},
    {"redirect/hook_adapter.cpp", 3, 3},
    {"sentinel/config_alias_hook.cpp", 1, 0},
    {"sentinel/crash_first_hook.cpp", 8, 0},
    {"sentinel/entry.cpp", 1, 0},
    {"sentinel/hand_pose_log_hook.cpp", 2, 0},
    {"sentinel/irradiance_default_hook.cpp", 1, 0},
    {"sentinel/login_prompt_hook.cpp", 3, 0},
    {"sentinel/login_title_hook.cpp", 1, 0},
    {"sentinel/menu_cards_hook.cpp", 1, 0},
    {"sentinel/obb_skip_hook.cpp", 3, 0},
    {"sentinel/observe_weapon_hook.cpp", 2, 0},
    {"sentinel/os_build_gate_hook.cpp", 1, 0},
    {"sentinel/path_rewrite_hook.cpp", 8, 0},
    {"sentinel/perf_probe_hook.cpp", 6, 0},
    {"sentinel/permission_wait_hook.cpp", 2, 0},
    {"sentinel/pns_provider_hook.cpp", 4, 0},
    {"sentinel/process_end_hook.cpp", 1, 0},
    {"sentinel/quit_hook.cpp", 1, 0},
    {"sentinel/render_config_hook.cpp", 5, 0},
    {"sentinel/resource_request_hook.cpp", 1, 0},
    {"sentinel/texture_menu_hook.cpp", 5, 0},
    {"sentinel/texture_quality_hook.cpp", 2, 0},
    {"sentinel/vk_ext_window.cpp", 2, 0},
    {"sentinel/vk_alloc_check.cpp", 1, 0},
    {"sentinel/vk_free_guard.cpp", 1, 0},
    {"social/menu_version_label.cpp", 1, 0},
    {"social/social_install.cpp", 2, 0},
    {"social/social_invite_gate.cpp", 1, 0},
};

constexpr std::size_t BudgetHandles() {
  std::size_t sum = 0;
  for (const HookBudgetRow& row : kHookBudget) sum += row.handles;
  return sum;
}

constexpr std::size_t BudgetCritical() {
  std::size_t sum = 0;
  for (const HookBudgetRow& row : kHookBudget) sum += row.critical;
  return sum;
}

constexpr bool BudgetRowsAreSane() {
  for (const HookBudgetRow& row : kHookBudget) {
    if (row.critical > row.handles) return false;
  }
  return true;
}

inline constexpr std::size_t kBudgetHandles = BudgetHandles();
inline constexpr std::size_t kBudgetCritical = BudgetCritical();

static_assert(BudgetRowsAreSane(), "a budget row cannot have more critical hooks than handles");
static_assert(kBudgetHandles + kGrowthHeadroom <= kRegistryCapacity,
              "the hooks the build declares plus the growth headroom no longer fit the hook registry: raise kRegistryCapacity");
static_assert(kBudgetHandles - kBudgetCritical + kGrowthHeadroom <= kRegistryCapacity - kCriticalReserve,
              "the normal hooks plus the growth headroom no longer fit below the critical reserve");
static_assert(kBudgetCritical <= kCriticalReserve,
              "the critical hooks (login, matchmaking redirect) no longer fit the reserve only they may use");

}  // namespace sentinel
