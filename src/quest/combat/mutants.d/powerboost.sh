# powerboost: each rule of src/quest/combat/powerboost.cpp, src/runtime/patch/powerboost_rules.h and powerboost_core.h removed or bent once;
# src/quest/tests/powerboost_test.cpp must
# fail on every one. Sourced by ../mutants.sh, which defines `runm <name> <file> <sed>`. The entry's text (powerboost_thunk.inc) is judged by
# check/powerboost.sh, not by the host test; this list does not cover it.
P=src/quest/combat/powerboost.cpp
C=src/quest/combat/powerboost_core.h
# the shared rules (#2339), also killed by the PC GTest, runtime/tests/test_powerboost_rules.cpp
R=src/runtime/patch/powerboost_rules.h
Q=src/quest/sentinel/quest_config.cpp
# install: the link word, then the cone; loud, in order
runm pb_link_refusal_ignored $P 's/^  if (got != sentinel::GotStatus::kOk) {$/  if (false) {/'
runm pb_link_refusal_quiet $P 's/{"reason", "hook_failed"}, {"failed_hook", "link"},/{"reason", "hook_failed"},/'
runm pb_no_bl_check        $P 's/(!ok || call != kConeCallWord)/(false \&\& !ok \&\& call != 0)/'
runm pb_unresolved_goes_on $P 's/if (!have \&\& stage >= kCone) {/if (!have \&\& false) {/'
runm pb_cone_ret_unset     $P 's/__atomic_store_n(\&nevr_combat_pb_cone_ret, base + pins.coneRet, __ATOMIC_RELEASE);.*$//'
runm pb_cone_ret_wrong     $P 's/__atomic_store_n(\&nevr_combat_pb_cone_ret, base + pins.coneRet,/__atomic_store_n(\&nevr_combat_pb_cone_ret, base + pins.coneCall,/'
runm pb_cone_ret_kept      $P '/^        __atomic_store_n(\&nevr_combat_pb_cone_ret, std::uintptr_t{0}, __ATOMIC_RELEASE);$/d'
runm pb_cone_flag_kept     $P '/^      if (r != sentinel::GotStatus::kOk) {$/{n;s/g_cone.store(false, std::memory_order_release);//}'
runm pb_refusal_quiet      $P 's/sentinel::LogFields(sentinel::LogLevel::kError, "combat_powerboost_cone_off",/sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_cone_off",/'
runm pb_hook_refusal_quiet $P 's/sentinel::LogFields(status == sentinel::GotStatus::kOk ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "combat_powerboost_hook",/sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_hook",/'
runm pb_partial_is_info    $P 's/sentinel::LogFields(full ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "combat_powerboost_install",/sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_install",/'
runm pb_stage_range_hi     $P 's/if (stage < kRead || stage > kCone) {/if (stage < kRead) {/'
runm pb_stage_range_lo     $P 's/if (stage < kRead || stage > kCone) {/if (stage > kCone) {/'
runm pb_runs_twice         $P 's/if (g_ran.exchange(true, std::memory_order_acq_rel)) {/if (false) {/'
runm pb_build_id_ignored   $P 's/if (std::strcmp(id, pinned::LibR15PatchedBuildId()) != 0) return Refused/if (false) return Refused/'
runm pb_no_tick            $P 's/if (!tick::Add(\&GameTick)) return Refused/if (false) return Refused/'
# the arena scope
runm pb_scope_always       $P 's/^inline bool Scoped() noexcept { return g_inScope.load(std::memory_order_acquire); }$/inline bool Scoped() noexcept { return true; }/'
runm pb_scope_lobby_off    $P 's/^  const bool in = scope::InCombatOrLobby(look);$/  const bool in = scope::InCombatMap(look);/'
runm pb_scope_stale_believed $P 's/^  const bool in = scope::InCombatOrLobby(look);$/  const bool in = scope::SeenCombatOrLobby();/'
runm pb_scope_class_dropped $P 's/^  const scope::LookClass cls = scope::ClassOf(look);$/  const scope::LookClass cls = scope::LookClass::kOther;/'
runm pb_scope_live_unchecked $P '/^  if (!scope::Live()) return Refused("scope_not_live"/d'
runm pb_scope_live_token   $P 's/return Refused("scope_not_live", stage,/return Refused("module_not_loaded", stage,/'
runm pb_scope_live_after_image $P '/^  if (!scope::Live()) return Refused("scope_not_live"/d; s/^  if (std::strcmp(id, pinned::LibR15PatchedBuildId()) != 0) return Refused("build_id_mismatch", stage, kNothing);$/&\n  if (!scope::Live()) return Refused("scope_not_live", stage, kNothing);/'
runm pb_scope_live_over_off $P '/^  if (!scope::Live()) return Refused("scope_not_live"/d; s/^ModuleResult InstallAt(sentinel::ImageLookup lookup, const Pins\& pins, int stage, const Fns\* fns) noexcept {$/&\n  if (!scope::Live()) return Refused("scope_not_live", stage, kNothing);/'
runm pb_scope_per_frame    $P 's/if (was == game \&\& frame % kScopeEveryFrames != 0) return;/if (was == game \&\& frame % 1 != 0) return;/'
runm pb_scope_never_again  $P 's/if (was == game \&\& frame % kScopeEveryFrames != 0) return;/if (was == game \&\& frame + 1 != 0) return;/'
runm pb_link_unscoped      $P 's/^  if (Scoped()) LinkAct(/  if (true) LinkAct(/'
runm pb_cone_unscoped      $P 's/if (!Scoped() || !g_cone.load(std::memory_order_acquire) || !scope::LookIsFresh()) return body;/if (!g_cone.load(std::memory_order_acquire) || !scope::LookIsFresh()) return body;/'
runm pb_scope_line_quiet   $P 's/"combat_powerboost_scope",/"combat_powerboost_scope_x",/'
# stage 1: read-only, capped lines
runm pb_take_uncapped      $P 's/if (k < cap) return true;/return true;/'
runm pb_cap_unannounced    $P 's/if (k == cap) {/if (false) {/'
runm pb_link_cap_early     $P 's/> kLinkCap) return;/>= kLinkCap) return;/'
runm pb_link_filter_short  $C 's/kLinkRepeatMs = 1000/kLinkRepeatMs = 100/'
# stage 2: the cone (its verdict only: ConeDecide's `send` has no Quest sender)
runm pb_cone_angle_lo      $R 's/if (angle >= 1 \&\& angle <= 180) return Bubble::kPowerBoost;/if (angle >= 0 \&\& angle <= 180) return Bubble::kPowerBoost;/'
runm pb_cone_angle_hi      $R 's/if (angle >= 1 \&\& angle <= 180) return Bubble::kPowerBoost;/if (angle >= 1 \&\& angle <= 360) return Bubble::kPowerBoost;/'
runm pb_cone_not_pb        $P 's/if (BubbleOf(angle) != Bubble::kPowerBoost) return body;/if (BubbleOf(angle) == Bubble::kNeither) return body;/'
runm pb_cone_finite        $R 's/    if (!std::isfinite(radius)) return 0;//'
runm pb_cone_owner_min     $R 's/kOwnerMinDist = 0.3f;/kOwnerMinDist = 0.05f;/'
runm pb_cone_owner_check   $P 's/if (dist < kOwnerMinDist) return Reject();/if (false) return Reject();/'
runm pb_cone_no_owner_body $P 's/if (owner == nullptr) return Reject();/if (owner == nullptr) return body;/'
runm pb_standin_near       $P 's/{1e30f, 0.0f, 0.0f}/{0.0f, 0.0f, 0.0f}/'
runm pb_standin_short      $P 's/std::uint8_t hi\[0xf40 - kBodyPos - 12\];/std::uint8_t hi[1];/'
runm pb_frame_radius       $P 's/kFrRadius = 0xe8/kFrRadius = 0xe0/'
runm pb_frame_index        $P 's/kFrIndex = 0xa0/kFrIndex = 0xa4/'
runm pb_rec_radius         $P 's/kRecRadius = 0x38/kRecRadius = 0x30/'
runm pb_rec_handle         $P 's/kRecHandle = 0x8,/kRecHandle = 0xc,/'
runm pb_body_pos           $P 's/kBodyPos = 0x8f8/kBodyPos = 0x900/'
runm pb_body_quat          $P 's/kBodyQuat = 0xbd0/kBodyQuat = 0xbd8/'
runm pb_cone_axis          $P 's/kAxis\[3\] = {0, 0, 1}/kAxis[3] = {0, 1, 0}/'
runm pb_cone_range         $R 's/dist <= range;/(dist <= range || true);/'
runm pb_cone_slack         $R 's/kConeSlackDeg = 5.0f/kConeSlackDeg = 0.0f/'
runm pb_cone_no_interval   $R 's/kLinkMinMs = 250/kLinkMinMs = 0/'
runm pb_cone_interval_long $R 's/kLinkMinMs = 250/kLinkMinMs = 2500/'
runm pb_cone_reuse         $R 's/kBubbleReuseMs = 2000/kBubbleReuseMs = 200000/'
runm pb_cone_line_per_call $P 's/if (now - was >= 500 \&\& g_lastConeLine/if (true \&\& g_lastConeLine/'
# the config key (quest_config_test: an integer 0..3, default 3)
runm pb_cfg_quiet          $Q 's/" rejected reason=out_of_range (default stays)");/" ok");/' quest-host-shared quest_config_test
# arena pays nothing, by count (the arena path of the link handler reads game memory / scans the levels before the scope test)
runm pb_arena_reads_before_scope $P 's/^  if (Scoped()) LinkAct(/  { bool ok_ = true; (void)SafeRead<std::uint32_t>(reinterpret_cast<std::uintptr_t>(target) + 0x48, \&ok_); }\n&/'
runm pb_arena_scans_before_scope $P 's/^#include "quest\/combat\/combat_scope.h"$/&\n#include "quest\/combat\/combat_level.h"/; s/^  if (Scoped()) LinkAct(/  (void)level::Scan(0);\n&/'
# the one look and the scope line's fields: the decision, the logged class and the logged level come from one record (combat_scope.h LastLook)
runm pb_one_look_in        $P 's/^  const bool in = scope::InCombatOrLobby(look);$/  const bool in = scope::InCombatOrLobby(scope::LastLook());/'
runm pb_one_look_kind      $P 's/^  const scope::LookClass cls = scope::ClassOf(look);$/  const scope::LookClass cls = scope::ClassOf(scope::LastLook());/'
runm pb_one_look_level     $P 's/{"level", sentinel::HexString(lv, look.level)}/{"level", sentinel::HexString(lv, scope::LastLook().level)}/'
runm pb_kind_other_renamed $P 's/{"kind", scope::LookClassName(cls)}/{"kind", cls == scope::LookClass::kOther ? "combat_or_lobby" : scope::LookClassName(cls)}/'
runm pb_kind_lobby_renamed $P 's/{"kind", scope::LookClassName(cls)}/{"kind", cls == scope::LookClass::kCombatOrLobby ? "combat_lobby" : scope::LookClassName(cls)}/'
runm pb_kind_nolook_renamed $P 's/{"kind", scope::LookClassName(cls)}/{"kind", cls == scope::LookClass::kNoLook ? "stale" : scope::LookClassName(cls)}/'
runm pb_level_zero         $P 's/{"level", sentinel::HexString(lv, look.level)}/{"level", sentinel::HexString(lv, 0)}/'
runm pb_msg_swapped        $P 's/{"msg", in ? "a combat map/{"msg", !in ? "a combat map/'
runm pb_kind_gate_in_only  $P 's/if (g_scopeKind.exchange(static_cast<int>(cls), std::memory_order_acq_rel) != static_cast<int>(cls) \&\&/if (g_scopeKind.exchange(in ? 1 : 0, std::memory_order_acq_rel) != (in ? 1 : 0) \&\&/'
runm pb_level_zero_stale   $P 's/{"level", sentinel::HexString(lv, look.level)}/{"level", sentinel::HexString(lv, cls == scope::LookClass::kStale ? 0 : look.level)}/'
# the scope's cadence (powerboost.md, "Arena"): the constant is changed in the header; the test pins the cadence as a literal (64 frames, 2 asks)
runm pb_cadence_16 src/quest/combat/powerboost.h 's/^inline constexpr std::uint32_t kScopeEveryFrames = 32;$/inline constexpr std::uint32_t kScopeEveryFrames = 16;/'
runm pb_cadence_64 src/quest/combat/powerboost.h 's/^inline constexpr std::uint32_t kScopeEveryFrames = 32;$/inline constexpr std::uint32_t kScopeEveryFrames = 64;/'
# the held answer (powerboost.md, "Arena"): the wrappers' scope test re-judges the atomic at call time, so a stopped tick drops the answer
# README rule 9: each in-scope body judges the answer at its call (the stopped-tick block), and no handler reads the clock (the arena block counts)
runm pb_link_stale_believed   $P '/^__attribute__((noinline)) void LinkAct(/,/^}/ s/^  if (!scope::LookIsFresh()) return;.*$//'
runm pb_cone_stale_believed   $P 's/ || !scope::LookIsFresh()) return body;/) return body;/'
runm pb_link_clock_in_handler $P 's/^  if (Scoped()) LinkAct(/  if (scope::LookIsFresh() \&\& Scoped()) LinkAct(/'
