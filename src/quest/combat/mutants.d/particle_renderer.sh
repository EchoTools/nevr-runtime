# particle_renderer: each rule of src/quest/combat/particle_renderer.cpp removed or bent once; src/quest/tests/particle_renderer_test.cpp must fail on every one. Sourced by ../mutants.sh, which
# defines `runm <name> <file> <sed> [<build dir> <test target>]`. Run: src/quest/combat/mutants.sh particle_renderer
F=src/quest/combat/particle_renderer.cpp
# the decision: on unless the key is false, and the reason names which
runm particle_renderer_decide_inverted     $F "s/  if (!configOn) return {false, GateReason::kConfigOff};/  if (configOn) return {false, GateReason::kConfigOff};/"
runm particle_renderer_decide_never_off    $F "s/  if (!configOn) return {false, GateReason::kConfigOff};/  if (configOn \&\& false) return {false, GateReason::kConfigOff};/"
runm particle_renderer_decide_off_is_on    $F "s/  if (!configOn) return {false, GateReason::kConfigOff};/  if (!configOn) return {true, GateReason::kConfigOff};/"
runm particle_renderer_decide_off_reason   $F "s/  if (!configOn) return {false, GateReason::kConfigOff};/  if (!configOn) return {false, GateReason::kDefault};/"
runm particle_renderer_decide_on_reason    $F "s/  return {true, GateReason::kDefault};/  return {true, GateReason::kConfigOff};/"
runm particle_renderer_decide_on_is_off    $F "s/  return {true, GateReason::kDefault};/  return {false, GateReason::kDefault};/"
# the stored decision: what GateOn reads
runm particle_renderer_store_always_on     $F "s/  g_on.store(decision.on, std::memory_order_release);/  g_on.store(true, std::memory_order_release);/"
runm particle_renderer_store_always_off    $F "s/  g_on.store(decision.on, std::memory_order_release);/  g_on.store(false, std::memory_order_release);/"
runm particle_renderer_store_missing       $F "s/  g_on.store(decision.on, std::memory_order_release);/  (void)decision;/"
runm particle_renderer_gateon_const_true   $F "s/bool GateOn() noexcept { return g_on.load(std::memory_order_acquire); }/bool GateOn() noexcept { return true; }/"
runm particle_renderer_gateon_const_false  $F "s/bool GateOn() noexcept { return g_on.load(std::memory_order_acquire); }/bool GateOn() noexcept { return false; }/"
runm particle_renderer_initial_on          $F "s/std::atomic<bool> g_on{false};/std::atomic<bool> g_on{true};/"
runm particle_renderer_reset_keeps         $F "s/^  g_on.store(false, std::memory_order_release);\$/  (void)0;/"
# the install line: Info for a choice, with the state, reason, key and scope
runm particle_renderer_install_level       $F "s/sentinel::LogLevel::kInfo, \"combat_particle_renderer_install\"/sentinel::LogLevel::kDebug, \"combat_particle_renderer_install\"/"
runm particle_renderer_install_off_error   $F "s/sentinel::LogLevel::kInfo, \"combat_particle_renderer_install\"/decision.on ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, \"combat_particle_renderer_install\"/"
runm particle_renderer_state_inverted      $F "s/{\"state\", decision.on ? \"on\" : \"off\"}/{\"state\", decision.on ? \"off\" : \"on\"}/"
runm particle_renderer_reason_inverted     $F "s/decision.reason == GateReason::kConfigOff ? \"off_config\" : \"default\"/decision.reason != GateReason::kConfigOff ? \"off_config\" : \"default\"/"
runm particle_renderer_reason_off_token    $F "s/GateReason::kConfigOff ? \"off_config\" : \"default\"/GateReason::kConfigOff ? \"config_off\" : \"default\"/"
runm particle_renderer_reason_on_token     $F "s/GateReason::kConfigOff ? \"off_config\" : \"default\"/GateReason::kConfigOff ? \"off_config\" : \"on\"/"
runm particle_renderer_switch_key          $F "s/{\"switch\", \"combat.particle_renderer\"}/{\"switch\", \"combat.pf\"}/"
runm particle_renderer_scope_token         $F "s/{\"scope\", \"combat_map\"}/{\"scope\", \"combat\"}/"
runm particle_renderer_msg_swapped         $F "s/{\"msg\", decision.on ? \"the particle-renderer gate is on/{\"msg\", !decision.on ? \"the particle-renderer gate is on/"
# the kill file: never read, one Warning when found
runm particle_renderer_legacy_file         $F "s/legacy::Present(\"particle_renderer.off\")/legacy::Present(\"particle_renderer.on\")/"
runm particle_renderer_legacy_always       $F "s/  if (legacy::Present(\"particle_renderer.off\")) {/  if (true) {/"
runm particle_renderer_legacy_never        $F "s/  if (legacy::Present(\"particle_renderer.off\")) {/  if (false) {/"
runm particle_renderer_legacy_level        $F "s/sentinel::LogLevel::kWarn, \"combat_particle_renderer_legacy_switch\"/sentinel::LogLevel::kInfo, \"combat_particle_renderer_legacy_switch\"/"
runm particle_renderer_legacy_file_field   $F "s/{\"file\", \"particle_renderer.off\"}/{\"file\", \"particle_renderer.on\"}/"
runm particle_renderer_legacy_replaced_by  $F "s/{\"replaced_by\", \"combat.particle_renderer: false\"}/{\"replaced_by\", \"combat.particle_renderer: true\"}/"
runm particle_renderer_legacy_msg          $F "s/the plugin's kill file is no longer read and changes nothing;/the plugin's kill file turns the gate off;/"
runm particle_renderer_legacy_turns_off    $F "s/  if (legacy::Present(\"particle_renderer.off\")) {/&\n    g_on.store(false, std::memory_order_release);/"
# the step's result
runm particle_renderer_result_installed    $F "s/  return {decision.on, decision.on ? \"installed\" : \"off_config\"};/  return {true, decision.on ? \"installed\" : \"off_config\"};/"
runm particle_renderer_result_off          $F "s/  return {decision.on, decision.on ? \"installed\" : \"off_config\"};/  return {false, decision.on ? \"installed\" : \"off_config\"};/"
runm particle_renderer_result_status_on    $F "s/decision.on ? \"installed\" : \"off_config\"};/decision.on ? \"on\" : \"off_config\"};/"
runm particle_renderer_result_status_off   $F "s/decision.on ? \"installed\" : \"off_config\"};/decision.on ? \"installed\" : \"off\"};/"
# the level scope: a combat map only, never the combat lobby, never an arena level
runm particle_renderer_lobby_counts        $F "s/constexpr bool kWithCombatLobby = false;/constexpr bool kWithCombatLobby = true;/"
runm particle_renderer_kind_inverted       $F "s/== level::Kind::kCombatOrLobby;/!= level::Kind::kCombatOrLobby;/"
runm particle_renderer_kind_not_arena      $F "s/return level::Classify(game, kWithCombatLobby, \&levelId) == level::Kind::kCombatOrLobby;/return level::Classify(game, kWithCombatLobby, \&levelId) != level::Kind::kEchoArena;/"
runm particle_renderer_classify_game       $F "s/level::Classify(game, kWithCombatLobby, /level::Classify(game \& 0, kWithCombatLobby, /"
runm particle_renderer_open_or             $F "s/return GateOn() \&\& InCombatMap(game);/return GateOn() || InCombatMap(game);/"
runm particle_renderer_open_no_switch      $F "s/return GateOn() \&\& InCombatMap(game);/return InCombatMap(game);/"
runm particle_renderer_open_no_level       $F "s/return GateOn() \&\& InCombatMap(game);/(void)game; return GateOn();/"
runm particle_renderer_open_game_arg       $F "s/return GateOn() \&\& InCombatMap(game);/return GateOn() \&\& InCombatMap(game \& 0);/"
# test support the tests rely on
runm particle_renderer_legacy_dir_noop     $F "s/void SetLegacyDirForTest(const char\* dir) noexcept { legacy::SetDirectoryForTest(dir); }/void SetLegacyDirForTest(const char* dir) noexcept { (void)dir; }/"
