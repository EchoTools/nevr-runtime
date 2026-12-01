# Combat behaviour the Quest sentinel changes in the game (#1737 plan 6a Q3): one file per behaviour, namespace
# nevr_quest::combat::<module>, log events combat_<module>_*, host tests in host_tests/groups/combat.cmake (`just test-quest-combat`). Included from
# src/quest/CMakeLists.txt after the sentinel, whose GOT backend it hooks through (nevr_quest_got_hook).
#
# Every file here runs on the hook path: it includes sentinel/callback_thunk.h, so it is built without exceptions (the contract
# in that header), with hidden visibility (nothing here may become an export, tests/quest TestExportAllowlist) and the
# warnings-as-errors flags its siblings use. The sentinel links this target; --exclude-libs keeps it out of the export set.
add_library(nevr_quest_combat STATIC
  aibots.cpp
  boosterpool.cpp
  bullet_velocity_guard.cpp
  bvh.cpp
  combat_active.cpp
  combat_install.cpp
  combat_level.cpp
  combat_scope.cpp
  combat_tick.cpp
  cosmetic_guards.cpp
  decals.cpp
  dronekill.cpp
  droneguard.cpp
  dronemuzzle.cpp
  ec.cpp
  ecfx.cpp
  equip_refire.cpp
  frozen_frame_exit.cpp
  fxtrail.cpp
  gamespace.cpp
  gunconnect.cpp
  headset_gates.cpp
  heaps.cpp
  hudmeter.cpp
  impact_sound.cpp
  instmodel.cpp
  levelname.cpp
  match_tags.cpp
  memsys.cpp
  meshstep.cpp
  music.cpp
  new_unlocks_clear.cpp
  peerclamp.cpp
  particle_renderer.cpp
  particle_event.cpp
  powerboost.cpp
  refresh_rate.cpp
  script_redirect.cpp
  season.cpp
  send_guard.cpp
  stuck_scanner.cpp
  shaderstep.cpp
  shieldgamma.cpp
  sound_symbol_guard.cpp
  table_step.cpp
  tablestep.cpp
  texel_buffer_guard.cpp
  texture_quest2.cpp
  voipdrop.cpp
  wallfire.cpp
  weapon_arm.cpp)
target_include_directories(nevr_quest_combat PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_compile_options(nevr_quest_combat PRIVATE
  -Wall -Wextra -Werror -fno-exceptions -fvisibility=hidden -fvisibility-inlines-hidden)
target_link_libraries(nevr_quest_combat PUBLIC nevr_quest_got_hook nevr::plugin_sdk nlohmann_json::nlohmann_json)  # nlohmann: runtime/compat/server_features.h (#2333)
# The host script-redirect registry (integration/CMakeLists.txt, nevr_quest_plugin), which script_redirect.cpp registers with (#2189).
target_link_libraries(nevr_quest_combat PUBLIC nevr_quest_plugin)
