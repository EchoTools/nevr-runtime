# Two DLLs (docs/adr/0008-bugsplat-host-and-nevr-runtime.md, docs/adr/0012-static-install-root.md):
#
#   nevr_host     BugSplat64.dll   the thin host that replaces the original crash reporter. The game statically
#                                  imports it, so it loads at process startup before WinMain. It installs the one
#                                  detour on the game's main wrapper, loads nevr-runtime.dll there, and keeps the
#                                  crash capture. Sources: host/, plus the two lifecycle units it needs.
#   nevr_runtime  nevr-runtime.dll everything else: the hooks, the plugin loader, the bridge, the game server.
#
# Uses MinHook for function hooking (built from extern/minhook)

# The units the host DLL and the host's test library compile. They carry the host's behaviour; none reads the
# runtime's globals or calls the NEVR logger. NEVR_HOST_TESTING is defined by nevr_host_core alone
# (tools/verify_host_seams.py).
set(NEVR_HOST_UNITS
    "host/bootstrap_diagnostics.cpp"
    "host/crash_capture.cpp"
    "host/crash_report_host.cpp"
    "host/crash_send_files.cpp"
    "host/crash_send_host.cpp"
    "host/crash_send_winhttp.cpp"
    "host/file_digest.cpp"
    "host/host_entry.cpp"
    "host/host_identity.cpp"
    "host/minidmp_sender_exports.cpp"
    "host/runtime_exports.cpp"
    "host/runtime_load.cpp"
    "host/runtime_rendezvous.cpp"
    "host/stop_line.cpp"
    # Self-update's swap at start (ADR 0024, sections 4 and 6). The vocabulary is the core's (core/update/names.cpp, shared with Quest).
    # The start itself is the engine's (core/update/engine_start.cpp, over the edges of core/update/edges.h); the host binds it to Win32.
    "../core/update/names.cpp"
    # The start's decision, journal, swap and rollback (ADR 0024, sections 4 and 6), platform-free: the host binds them to Win32
    # in host/update_swap.cpp. The runtime's Win32 UpdateFs (lifecycle/update_fs_win32.cpp) is not a host unit.
    "../core/update/engine_start.cpp"
    "host/update_seams.cpp"
    "host/update_swap.cpp"
    # The signature verifier and the pins it checks against (ADR 0012: the host verifies nevr-runtime.dll before it loads it).
    "ext/plugin_pins.cpp"
    "ext/plugin_signature.cpp"
    "lifecycle/game_image_guard.cpp"
    # The host's own crash report (#1689): the shared report writer (core/crash_report.cpp; the host links no nevr_core) and the
    # PC pieces the runtime's report uses too (compiled into both DLLs, as game_image_guard is).
    "../core/crash_report.cpp"
    "lifecycle/crash_report_pe.cpp"
    "lifecycle/crash_report_win_common.cpp"
)

set(PATCHES_SOURCES
    "lifecycle/dllmain.cpp"
    "lifecycle/initialize.cpp"
    # Compiled into both DLLs (the host checks the game image at attach, the runtime again before it initializes).
    "lifecycle/game_image_guard.cpp"
    "lifecycle/runtime_entry.cpp"
    "lifecycle/runtime_exports.cpp"
    # PC self-update, the runtime's half (ADR 0024, sections 3 and 6; #1200): the decisions (core/update/policy.cpp), the check and
    # the confirmation (core/update/engine_check.cpp), the worker's threads (core/update/worker.cpp), the PC edge (the Win32 fs, the
    # wide-text conversions) and the binding to the process (the core's C ABI, the verifier, the log). The names and the digest are
    # the host's units, compiled into both DLLs as game_image_guard and the verifier are.
    "../core/update/policy.cpp"
    "../core/update/engine_check.cpp"
    "../core/update/worker.cpp"
    # The core's C binding (installer/include/nevr_install.h), shared with the Quest runtime (src/quest/sentinel/CMakeLists.txt).
    "../core/update/core_ffi.cpp"
    # The start's pure decisions, ParsePending and LastUpdateTrial (PLAN-v7 G9), are read by the PC client's boot edge (lifecycle/cdn_start.cpp),
    # so the runtime compiles the engine's start unit and the names it reads (the host compiles both in NEVR_HOST_UNITS, its own copy).
    "../core/update/names.cpp"
    "../core/update/engine_start.cpp"
    "lifecycle/update_fs_win32.cpp"
    "lifecycle/update_run.cpp"
    "lifecycle/update_process.cpp"
    "host/file_digest.cpp"
    "log/boot_log_tee.cpp"
    "lifecycle/cli.cpp"
    "lifecycle/boot.cpp"
    "lifecycle/cdn_start.cpp"
    "lifecycle/config.cpp"
    "lifecycle/arena_round_time.cpp"
    "lifecycle/arena_rules_hook.cpp"
    "lifecycle/service_map.cpp"
    "lifecycle/service_redirect.cpp"
    "lifecycle/stable_string_pool.cpp"
    "lifecycle/service_config.cpp"
    "lifecycle/nevr_root_move.cpp"
    "lifecycle/cli_reject.cpp"
    "lifecycle/config_yaml_source.cpp"
    "lifecycle/login_redirect_override.cpp"
    "patch/mode_patches.cpp"
    "patch/loading_tips.cpp"
    "patch/coop_ai_trace.cpp"
    "lifecycle/crash_recovery.cpp"
    "lifecycle/return_to_lobby.cpp"
    "lifecycle/crash_dump_format.cpp"
    "lifecycle/crash_first_filter.cpp"
    "lifecycle/crash_first_win.cpp"
    "lifecycle/crash_report_pe.cpp"
    "lifecycle/crash_report_win.cpp"
    "lifecycle/crash_report_win_common.cpp"
    "hook/hook_guard.cpp"
    "hook/hook_liveness.cpp"
    # #600: hooks into the game's script DLLs, installed as each loads (runtime/hook/script_hooks.h).
    "hook/script_hooks.cpp"
    "hook/script_resource_hook.cpp"
    # EchoCombat: he_is_the_cat's three plugins, ported, see runtime/combat/combat.h
    "combat/announcer_callouts.cpp"
    # #2242 (H-BARR): the UMBRAL VEIL and NEUTRON barrier copies' value sites (runtime/combat/barrier_copies.h).
    "combat/barrier_copies.cpp"
    "combat/clock_pause.cpp"
    "combat/capture_scores.cpp"
    "combat/capture_time.cpp"
    "combat/clock_pause.cpp"
    "combat/combat.cpp"
    # #2243 (S58): the one PC edge of the combat core's port, created on the first frame (runtime/combat/combat_edge.h).
    "combat/combat_edge.cpp"
    "combat/dot_script.cpp"
    "combat/dot_trigger.cpp"
    "combat/drone_script.cpp"
    # PLAN-v7 H-CTRL (#2242): the gear controller's chain decisions (pure; no site is patched yet, see its header).
    "combat/gear_controller.cpp"
    "combat/loc_script.cpp"
    "combat/orb_pause.cpp"
    "combat/point_rate.cpp"
    "combat/podium_pages.cpp"
    "combat/rules_button.cpp"
    "combat/wall_script.cpp"
    "combat/script_guard.cpp"
    "combat/shared_magazine.cpp"
    "combat/station_cells.cpp"
    "combat/team_ready.cpp"
    "combat/unlock_time.cpp"
    # #1424: content packs served from the nEVR root (runtime/content/content_pack.h).
    "content/content_json.cpp"
    "content/content_pack.cpp"
    "content/content_pack_install.cpp"
    # ADR 0048 decision 6: a map's script DLLs, held and served through the load rewriter (runtime/content/script_provider.h).
    "content/script_provider.cpp"
    "content/map_scripts_install.cpp"
    "content/cdn_scripts_install.cpp"
    # docs/adr/0048 decision 5: the config-alias lookup detour, installed only when a mounted map stages an alias.
    "content/config_alias_hook.cpp"
    # ADR 0048 decision 9: the session map pin's PC half (the pure part is core/map_session_pin.cpp, in nevr_core).
    "content/map_session_pin_game.cpp"
    # PLAN-v7 5.5 "Feed" (R11): the client's cargo feed (the PC edge of core/cargo_session_pin.h CargoFeed).
    "content/cargo_pin.cpp"
    "content/map_channel.cpp"
    "combat/cat_compat.cpp"
    "combat/write_gate.cpp"
    # #2336: the bullet spawn's one detour; PowerBoost's drop and DroneFix's tracer rule are filters on it.
    "combat/bullet_spawn_hook.cpp"
    "combat/dronefix.cpp"
    "combat/powerboost.cpp"
    "combat/veilnet.cpp"
    "hook/export_trace_thunk.cpp"
    "hook/export_tracer.cpp"
    "lifecycle/state_machine.cpp"
    "ext/plugin_loader.cpp"
    # Plugin API v10: the host's broadcast calls a plugin's context points at (the handler table and typed messages of compat/peer_message.cpp).
    "ext/plugin_broadcast.cpp"
    "ext/plugin_load_plan.cpp"
    "ext/plugin_manifest.cpp"
    "ext/plugin_signature.cpp"
    "ext/plugin_pins.cpp"
    "ext/plugin_tree.cpp"
    "ext/plugin_trust.cpp"
    "ext/self_provenance.cpp"
    "ext/module_loader.cpp"
    "patch/resource_override.cpp"
    "patch/asset_cache.cpp"
    # #938: the nEVR section of the in-game CREDITS page (pure logic in credits_text.h).
    "patch/credits_text.cpp"
    # #1423: AI bots on a dedicated server (pure logic in server_bots.h).
    "patch/server_bots.cpp"
    # #1422: a server's match team size (pure logic in server_team_size.h).
    "patch/server_team_size.cpp"
    # #2109: a server's frame wait: raw pings answered as they arrive (pure logic in server_frame_wait.h).
    "patch/server_frame_wait.cpp"
    "patch/asset_registry.cpp"
    "patch/plugin_assets.cpp"
    # #2161: plugin resource sets, served through the resolver hook in plugin_assets.cpp from a shadow manifest.
    "patch/resource_sets.cpp"
    # docs/adr/0048: the PC's nevr_maps::MapFs, the map channel's file seam (its Env is nevr_cdn::WindowsEnv, env_windows.cpp).
    "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp"
    # docs/adr/0048 (the recipes): the player's own stock, read for a map's recipe rebuild; the shared half is core/stock_source.cpp.
    "cargo/stock_source.cpp"
    "${CMAKE_SOURCE_DIR}/src/core/stock_source.cpp"
    "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
    "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
    "compat/ws_bridge.cpp"
    # #708: the session router Quest ships and the ixwebsocket adapters ws_bridge.cpp hands game sockets to.
    "compat/session_router.cpp"
    "compat/ws_session_transport.cpp"
    "compat/login_profile.cpp"
    "compat/evr_codec.cpp"
    "compat/self_check.cpp"
    # #2365: nEVR's control messages on the game's broadcaster (compat/peer_message_rules.h decides, compat/peer_message_targets.h pins).
    "compat/peer_message.cpp"
    "compat/social_names.cpp"
    "patch/xpid_patch.cpp"
    "frame/frame_stats.cpp"
    "frame/tick.cpp"
    "frame/window_watch.cpp"
    "patch/binary_bug_fixes.cpp"
    "patch/pnsrad_enabler.cpp"
    "patch/provider_name_redirect.cpp"
    "patch/mic_provider.cpp"
    "patch/party_invite_gate.cpp"
    "patch/invite_choice_hook.cpp"
    "patch/invite_wizard_hook.cpp"
    "patch/invite_transport_curl.cpp"
    "patch/invite_service.cpp"
    "patch/invite_answer_apply.cpp"
    "patch/invite_join_game.cpp"
    # #1139, docs/adr/0022: the render configuration as one log line (pure model, and the two observer hooks).
    "patch/render_config.cpp"
    "patch/render_config_hook.cpp"
    # #1419, docs/adr/0022: the GPU score the auto-selector reads, filled when the game's own rating is zero (pure rule).
    "patch/gpu_score.cpp"
    "patch/early_quit_lockout.cpp"
    # #1774 P13: the dedicated lobby's allow_incoming bit, forced by a hook on CBroadcaster::Initialize (pure rule in server/broadcaster_config.h).
    "patch/broadcaster_allow_incoming.cpp"
    # Peer timeout log: the platform half; the pure rules are header only (patch/peer_timeout_log_rules.h).
    "patch/peer_timeout_log.cpp"
    "patch/lobby_full_backoff.cpp"
    # #2163: [NEVR.MATCH] records for a lobby session success and the join it queues (pure rules in queued_join_log_rules.h).
    "patch/queued_join_log.cpp"
    # #2333: the current server's features, read from the lobby settings the client receives (compat/server_features.h).
    "patch/lobby_settings_hook.cpp"
    # The game's deadlock monitor thread (CDeadlockMonitor::Main): whole-function hook, stall check removed (pure loop in deadlock_monitor_loop.h).
    "patch/deadlock_monitor.cpp"
    "patch/noovr_arglookup.cpp"
    "patch/menu_version_label.cpp"
    # #906, ADR 0017 D4: the main-menu cards (pure logic in menu_page.h and menu_cards.h).
    "patch/menu_cards.cpp"
    # #1420: the magnum, smg, Chain and rifle bullets get particle effects (pure logic in netgun_bullets.h).
    "patch/netgun_bullets.cpp"
    # #1420: the netgun bullet ids of the four unfinished weapons (pure logic in netgun_bullet_ids.h).
    "patch/netgun_bullet_ids.cpp"
    "patch/splash_skip.cpp"
    # #2121: the equipment change the game drops is applied again (pure logic in equipment_refire_rules.h).
    "patch/equipment_refire.cpp"
    # #2410: a clear of the new unlocks made while a profile update is unacknowledged is sent after it (pure logic in new_unlocks_clear_rules.h).
    "patch/new_unlocks_clear.cpp"
    # S56b: the one detour on echovr.exe's ovr_GetInputState wrapper and its filter list (pure logic in input_filter_rules.h).
    "patch/input_filter_hook.cpp"
    # #896, #906: the UI text writer (pure logic in ui_text.h).
    "patch/ui_text.cpp"
    "patch/ui_texture_mips.cpp"
    "patch/dinput_enumerate.cpp"
    "patch/social_facade.cpp"
    "patch/social_facade_object.cpp"
    "log/builtin_filter.cpp"
    # #2634: the filter's config types, defaults and parsers, pure (no Windows API), so a test links them.
    "log/log_filter_config.cpp"
    "log/runtime_adapter_note.cpp"
    # #2245: the game's error dialog; the lines it logs are recorded at error.
    "log/error_dialog_level.cpp"
    "log/symcache.cpp"
    "log/symcache_data.cpp"
    "log/url_diagnostics.cpp"
    "patch/broadcaster_guard.cpp"
    "hook/dll_load_hook.cpp"
    # The shared CDN core (docs/adr/0045) and the PC's Env. The core is platform-neutral; env_windows.cpp is the Win32 edge.
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_limits.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_validate.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_manifest.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_plan.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_script_gate.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_demand.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_store.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_run.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_prefetch.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_boot_fetch.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_resolver.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.cpp"
    "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp"
    "patch/headless_graphics.cpp"
    "hook/symbol_corpus.cpp"
    "server/gameserver.cpp"
    "server/gameserver_callbacks.cpp"
    "server/gameserver_telemetry.cpp"
    "server/gameserver_serverdb.cpp"
    "server/registration_envelope.cpp"
    "server/registration_metadata.cpp"
    "server/registered_levels.cpp"
    "server/installed_levels.cpp"
    "server/telemetry_game_type.cpp"
    "server/game_type_table.h"
    "server/messages.cpp"
    "server/lobby_settings_relay.cpp"
    "server/server_context.cpp"
    "server/websocket_client.cpp"
    "server/websocket_frame.cpp"
    "server/protobuf_transport.cpp"
    "server/session_success_dispatch.cpp"
    "server/callback_unregistration.cpp"
    "server/session_unregister.cpp"
    "server/main_thread_handoff.cpp"
    "server/serverdb_uri.cpp"
    "server/telemetry_streamer.cpp"
    "server/bearer_reconnect_auth.cpp"
    "server/upnp.cpp"
    # The UPnP mapping a registration waits for, run off the game thread (server/upnp_announce.h).
    "server/upnp_announce.cpp"
    # The ServerDB token a registration waits for, minted off the game thread (server/serverdb_token_wait.h).
    "server/serverdb_token_wait.cpp"
    # #1737: the join hold on a dedicated server (pure logic in server/join_hold_rules.h).
    "server/join_hold.cpp"
    "server/map_hold.cpp"
    "server/session_demand.cpp"
    # Level-load and boot timing records (runtime/hook/load_timing_rules.h).
    "hook/load_timing.cpp"
)

set(PATCHES_HEADERS
    "hook/patching.h"
    "lifecycle/initialize.h"
    "lifecycle/game_image_guard.h"
    "lifecycle/runtime_exports.h"
    "lifecycle/export_guard.h"
    "log/boot_lines.h"
    "log/boot_log_tee.h"
    "log/boot_replay.h"
    "lifecycle/cli.h"
    "lifecycle/boot.h"
    "lifecycle/cdn_start.h"
    "lifecycle/cdn_start_rules.h"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_env.h"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.h"
    "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.h"
    "lifecycle/config.h"
    "lifecycle/config_redirect_result.h"
    "lifecycle/service_map.h"
    "lifecycle/service_redirect.h"
    "lifecycle/stable_string_pool.h"
    "lifecycle/service_config.h"
    "lifecycle/login_redirect_override.h"
    "patch/mode_patches.h"
    "patch/loading_tips.h"
    "patch/coop_ai_trace.h"
    "patch/coop_ai_trace_rules.h"
    "patch/broadcaster_allow_incoming.h"
    "patch/render_config.h"
    "patch/render_config_hook.h"
    "patch/gpu_score.h"
    "lifecycle/crash_recovery.h"
    "lifecycle/return_to_lobby.h"
    "lifecycle/return_to_lobby_hold.h"
    "lifecycle/server_timestep.h"
    "lifecycle/cmdline_strip.h"
    "lifecycle/timestep_log.h"
    "lifecycle/server_bringup.h"
    "lifecycle/crash_dump_format.h"
    "lifecycle/crash_first_filter.h"
    "lifecycle/crash_first_report.h"
    "lifecycle/crash_first_win.h"
    "lifecycle/readable_memory.h"
    "lifecycle/console_ctrl_policy.h"
    "lifecycle/veh_policy.h"
    "lifecycle/boot_hook_policy.h"
    "lifecycle/crash_recovery_sites.h"
    "patch/resource_override.h"
    "patch/server_bots.h"
    "patch/server_bots_install.h"
    "patch/server_team_size.h"
    "patch/server_team_size_install.h"
    "patch/server_frame_wait.h"
    "patch/server_frame_wait_env.h"
    "patch/server_frame_wait_install.h"
    "patch/asset_cache.h"
    "patch/asset_registry.h"
    "patch/plugin_assets.h"
    "lifecycle/state_machine.h"
    "ext/plugin_loader.h"
    "ext/plugin_broadcast.h"
    "ext/builtin_plugin_table.h"
    "ext/plugin_load_plan.h"
    "ext/plugin_load_plan_build.h"
    "ext/plugin_manifest.h"
    "ext/plugin_manager_model.h"
    "ext/module_loader.h"
    "hook/process_memory.h"
    "hook/addresses.h"
    "compat/ws_bridge.h"
    "compat/socket_role.h"
    "patch/invite_wizard.h"
    "patch/invite_worker.h"
    "patch/invite_answer_apply.h"
    "patch/invite_join.h"
    "patch/invite_join_game.h"
    "patch/invite_answer_text.h"
    "patch/invite_transport.h"
    "patch/invite_transport_curl.h"
    "patch/invite_service.h"
    "patch/invite_config.h"
    "patch/menu_page.h"
    "patch/menu_slots.h"
    "patch/menu_cards.h"
    "patch/netgun_bullets.h"
    "patch/netgun_bullet_ids.h"
    "patch/guild_picker.h"
    "compat/evr_codec.h"
    "compat/lobby_frame.h"
    "compat/lobby_join_state.h"
    "patch/party_follow_dedup_rules.h"
    "patch/follow_record_rules.h"
    "patch/xpid_patch.h"
    "frame/frame_stats.h"
    "frame/tick.h"
    "patch/binary_bug_fixes.h"
    "patch/pnsrad_enabler.h"
    "patch/provider_name_redirect.h"
    "patch/pnsrad_load_queue.h"
    "patch/mic_provider.h"
    "patch/party_invite_gate.h"
    "patch/social_facade.h"
    "patch/social_facade_install.h"
    "log/builtin_filter.h"
    "log/bridge_line.h"
    "log/rate_limiter.h"
    "log/passthrough_forward_rules.h"
    "log/collapse_format_rules.h"
    "log/symcache.h"
    "log/url_diagnostics.h"
    "log/security_diagnostics.h"
    "patch/broadcaster_guard.h"
    "hook/dll_load_hook.h"
    "hook/export_trace_policy.h"
    "hook/export_trace_thunk.h"
    "hook/export_tracer.h"
    "patch/headless_graphics.h"
    "hook/symbol_corpus.h"
    "server/gameserver.h"
    "server/gameserver_internal.h"
    "server/guid_text.h"
    "server/session_envelopes.h"
    "server/slot_index.h"
    "server/registration_envelope.h"
    "server/server_context.h"
    "server/websocket_client.h"
    "server/websocket_frame.h"
    "server/protobuf_transport.h"
    "server/session_success_dispatch.h"
    "server/callback_unregistration.h"
    "server/session_unregister.h"
    "server/main_thread_handoff.h"
    "server/serverdb_uri.h"
    "server/telemetry_streamer.h"
    "server/bearer_reconnect_auth.h"
    "server/serialized_mint.h"
    "server/messages.h"
    "server/lobby_settings_relay.h"
    "server/upnp.h"
    "server/upnp_announce.h"
    "server/serverdb_token_wait.h"
    "server/constants.h"
    "server/event_ring_buffer.h"
    "server/telemetry_snapshot.h"
    "server/telemetry_events.h"
)

add_library(nevr_runtime SHARED ${PATCHES_SOURCES} ${PATCHES_HEADERS})
# he_is_the_cat's three EchoCombat files (runtime/combat/combat.h), ported nearly as he wrote them. Their MSVC
# __try/__except blocks are EC_TRY/EC_EXCEPT (cat_compat.h): a setjmp, so GCC warns (-Wclobbered) for every local that
# is live across it. A local is stale after a fault only if the block wrote it before the fault and code after the
# block reads it; that is not audited block by block here, and replacing EC_TRY with checked reads is listed as debt
# for the careful path in the PR that adds this. Every other warning stays an error for these files.
set_source_files_properties(combat/dronefix.cpp combat/powerboost.cpp combat/veilnet.cpp
  PROPERTIES COMPILE_OPTIONS "-Wno-clobbered")

target_compile_definitions(nevr_runtime PRIVATE NEVR_USE_MINHOOK PROTOBUF_STATIC_LIB)

target_precompile_headers(nevr_runtime PRIVATE "${CMAKE_SOURCE_DIR}/src/core/pch.h")
# NOTE: neither ${CMAKE_CURRENT_SOURCE_DIR} nor any subdirectory of it is on
# this list, and that is the point. Those two entries are what let 44 files sit
# flat in one directory and include each other by bare basename, which is how
# the tree got this way. Every include is now path-qualified from src/ —
# "runtime/hook/addresses.h" — so the spelling states which area it reaches
# into. Re-adding a directory here silently re-enables the flat namespace.
target_include_directories(nevr_runtime PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)

# #938: the project section of the in-game CREDITS page is rendered from config/credits.json at build time and
# compiled in (patch/credits_block.h declares it). A name the page cannot show, or a file that does not
# validate, fails this step and so the build; nothing is cut or dropped at run time.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEVR_CREDITS_BLOCK_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/credits_block.cpp")
add_custom_command(
  OUTPUT "${NEVR_CREDITS_BLOCK_CPP}"
  COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/render_credits.py"
          --ingame-source "${NEVR_CREDITS_BLOCK_CPP}" --json "${CMAKE_SOURCE_DIR}/config/credits.json"
  DEPENDS "${CMAKE_SOURCE_DIR}/config/credits.json" "${CMAKE_SOURCE_DIR}/tools/render_credits.py"
  COMMENT "Rendering the in-game credits block from config/credits.json"
  VERBATIM)
target_sources(nevr_runtime PRIVATE "${NEVR_CREDITS_BLOCK_CPP}")
set_source_files_properties("${NEVR_CREDITS_BLOCK_CPP}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

find_package(CURL REQUIRED)

find_package(ixwebsocket CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(miniupnpc CONFIG REQUIRED)
find_package(zstd CONFIG REQUIRED)  # the friend-name lookup decodes the profile reply (compat/social_names.cpp)

find_package(ZLIB REQUIRED)  # server/lobby_settings_relay.cpp inflates the game service's lobby settings frame (#905)
target_link_libraries(nevr_runtime PRIVATE minhook nevr_combat nevr_core version zstd::libzstd ZLIB::ZLIB CURL::libcurl ixwebsocket::ixwebsocket nlohmann_json::nlohmann_json miniupnpc::miniupnpc nevr_api ws2_32 nevr_platform_compat nevr_token_auth ole32 crypt32 advapi32)

# The core install method (installer/, ADR 0023), statically linked into nevr-runtime.dll for the update worker (ADR 0024, section 3: one
# signed file, no extra DLL for the plugin gate to verify). Cargo builds the staticlib from the committed Cargo.lock, locked, for the
# toolchain's own Windows target; the runtime links it and the system libraries rustc names for it (`--print native-static-libs`).
# NEVR_UPDATE_CORE is ON when cargo is found and OFF when it is not (a configure-time warning says so); -DNEVR_UPDATE_CORE=ON makes a
# missing cargo an error, -DNEVR_UPDATE_CORE=OFF skips the core. A runtime built without it ends every check in
# `update check action=failed reason=core_open_failed`, one line per launch, and never updates.
# A version run of build.yml links a prebuilt library (NEVR_INSTALL_LIB) the core-library job builds; the build job has no Rust toolchain.
set(NEVR_UPDATE_CORE AUTO CACHE STRING "Link the Rust core install method into nevr-runtime.dll for PC self-update: ON, OFF or AUTO (on when cargo is found)")
set_property(CACHE NEVR_UPDATE_CORE PROPERTY STRINGS AUTO ON OFF)
set(NEVR_INSTALL_LIB "" CACHE FILEPATH "A prebuilt core library to link instead of building it with cargo (build.yml's core-library job hands one over)")
set(NEVR_UPDATE_CORE_ENABLED OFF)
if(NOT NEVR_UPDATE_CORE STREQUAL "OFF")
  if(NEVR_INSTALL_LIB)
    if(NOT EXISTS "${NEVR_INSTALL_LIB}")
      message(FATAL_ERROR "NEVR_INSTALL_LIB names ${NEVR_INSTALL_LIB}, which does not exist")
    endif()
    set(NEVR_UPDATE_CORE_ENABLED ON)
  else()
    find_program(NEVR_CARGO cargo HINTS "$ENV{CARGO_HOME}/bin" "$ENV{HOME}/.cargo/bin")
    if(NEVR_CARGO)
      set(NEVR_UPDATE_CORE_ENABLED ON)
    elseif(NEVR_UPDATE_CORE STREQUAL "ON")
      message(FATAL_ERROR "NEVR_UPDATE_CORE=ON: nevr-runtime.dll links the Rust core install method (ADR 0024) and neither cargo nor NEVR_INSTALL_LIB was given. "
                          "Install a Rust toolchain with the x86_64-pc-windows-gnu target.")
    else()
      message(WARNING "cargo was not found: nevr-runtime.dll is built WITHOUT the core install method and will never update itself "
                      "(ADR 0024). Install a Rust toolchain, or pass -DNEVR_UPDATE_CORE=OFF to silence this.")
    endif()
  endif()
endif()
if(NEVR_UPDATE_CORE_ENABLED)
  if(MSVC)
    set(NEVR_INSTALL_TARGET "x86_64-pc-windows-msvc")
    set(NEVR_INSTALL_LIB_NAME "nevr_install.lib")
  else()
    set(NEVR_INSTALL_TARGET "x86_64-pc-windows-gnu")
    set(NEVR_INSTALL_LIB_NAME "libnevr_install.a")
  endif()
  if(NOT NEVR_INSTALL_LIB)
  string(TOUPPER "${NEVR_INSTALL_TARGET}" NEVR_INSTALL_TARGET_UPPER)
  string(REPLACE "-" "_" NEVR_INSTALL_TARGET_UPPER "${NEVR_INSTALL_TARGET_UPPER}")
  set(NEVR_INSTALL_DIR "${CMAKE_BINARY_DIR}/installer-lib")
  set(NEVR_INSTALL_LIB "${NEVR_INSTALL_DIR}/${NEVR_INSTALL_TARGET}/release/${NEVR_INSTALL_LIB_NAME}")
  file(GLOB_RECURSE NEVR_INSTALL_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/installer/src/*.rs")
  set(NEVR_INSTALL_ENV "")
  if(NOT MSVC)
    list(APPEND NEVR_INSTALL_ENV "CARGO_TARGET_${NEVR_INSTALL_TARGET_UPPER}_LINKER=${CMAKE_C_COMPILER}")
  endif()
  add_custom_command(
    OUTPUT "${NEVR_INSTALL_LIB}"
    COMMAND ${CMAKE_COMMAND} -E env ${NEVR_INSTALL_ENV}
            "${NEVR_CARGO}" build --locked --release --target ${NEVR_INSTALL_TARGET} --lib
            --manifest-path "${CMAKE_SOURCE_DIR}/installer/Cargo.toml" --target-dir "${NEVR_INSTALL_DIR}"
    DEPENDS ${NEVR_INSTALL_SOURCES} "${CMAKE_SOURCE_DIR}/installer/Cargo.toml" "${CMAKE_SOURCE_DIR}/installer/Cargo.lock"
            "${CMAKE_SOURCE_DIR}/installer/pinned-keys.txt"
    COMMENT "Building the core install method (installer/) for nevr-runtime.dll"
    VERBATIM)
  add_custom_target(nevr_install_core DEPENDS "${NEVR_INSTALL_LIB}")
  endif()
  # The libraries the Rust std of the static library imports (`cargo rustc --print native-static-libs`; tools/internal/updatewiring checks
  # this list against the toolchain): synchronization is WaitOnAddress/WakeByAddress*, which Rust 1.100 std uses for its locks.
  add_library(nevr_install STATIC IMPORTED GLOBAL)
  set_target_properties(nevr_install PROPERTIES IMPORTED_LOCATION "${NEVR_INSTALL_LIB}"
    INTERFACE_LINK_LIBRARIES "bcrypt;advapi32;kernel32;ntdll;userenv;ws2_32;dbghelp;synchronization")
  if(TARGET nevr_install_core)
    add_dependencies(nevr_install nevr_install_core)
  endif()
  target_link_libraries(nevr_runtime PRIVATE nevr_install)
  target_compile_definitions(nevr_runtime PRIVATE NEVR_UPDATE_CORE_LINKED=1)
endif()

# yaml-cpp backs src/core/nevr_config (compiled into nevr_core, which links it).
# The DLL links it directly as well; it is the only production target that uses nevr_config.
target_link_libraries(nevr_runtime PRIVATE yaml-cpp::yaml-cpp)

# The two files here that read the version (cmake/nevr_build_identity.cmake); a property of this directory, so every
# target below that compiles them (test_behavioral compiles ws_bridge.cpp) gets it too.
nevr_build_identity_define(TARGET nevr_runtime READS VERSION
  SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/lifecycle/initialize.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/compat/ws_bridge.cpp")
# The host states the same version and commit as the runtime in a literal of its own (host/host_identity.cpp):
# tools/package_release.py refuses a pair that disagrees.
nevr_build_identity_define(TARGET nevr_runtime READS VERSION COMMIT_FULL
  SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/host/host_identity.cpp")

# The host units use no precompiled header: the host links no nevr_core, and nevr_host_core and nevr_host build them alike.
set_source_files_properties(${NEVR_HOST_UNITS} host/host_dllmain.cpp host/runtime_exports.cpp lifecycle/system_module_loader.cpp
                            PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# Disable PCH for files using ixwebsocket/nlohmann-json — headers conflict with Windows.h macros
set_source_files_properties(combat/combat_edge.cpp ext/plugin_broadcast.cpp compat/peer_message.cpp compat/ws_bridge.cpp compat/session_router.cpp compat/ws_session_transport.cpp compat/social_names.cpp compat/evr_codec.cpp compat/self_check.cpp patch/asset_cache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# #20: the export tracer's thunk layer is windows.h plus a global assembly block; the tracer logs through core.
set_source_files_properties(hook/export_trace_thunk.cpp hook/export_tracer.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# The CDN core and its PC Env: the core includes no windows.h, and env_windows.cpp and windows_map_fs.cpp define NOMINMAX themselves, so
# neither takes the PCH.
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/cdn/cdn_limits.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_validate.cpp
  ${CMAKE_SOURCE_DIR}/src/cdn/cdn_manifest.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_plan.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_script_gate.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_demand.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_store.cpp
  ${CMAKE_SOURCE_DIR}/src/cdn/cdn_run.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_prefetch.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_boot_fetch.cpp ${CMAKE_SOURCE_DIR}/src/cdn/cdn_resolver.cpp
  ${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.cpp ${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp
  ${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# N133 S3: service_map.cpp (pure, yaml-cpp-free but must stay PCH-agnostic so the
# test can link it) and service_config.cpp (defines NOMINMAX before windows.h, as
# the core PCH pulls windows.h WITHOUT NOMINMAX and its min/max macros break
# <optional>/<set>). Same reason nevr_config.cpp skips the PCH.
set_source_files_properties(
  lifecycle/service_map.cpp
  lifecycle/service_redirect.cpp
  lifecycle/stable_string_pool.cpp
  lifecycle/service_config.cpp
  lifecycle/nevr_root_move.cpp
  lifecycle/cli_reject.cpp
  lifecycle/config_yaml_source.cpp
  lifecycle/login_redirect_override.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# N134 S6: plugin_load_plan.cpp is the pure builder — nevr_config + nlohmann-json,
# no windows.h. Same reason as service_map.cpp: it must stay PCH-agnostic (defines
# NOMINMAX before nlohmann, which pulls <limits>) so the test links it standalone.
set_source_files_properties(ext/plugin_load_plan.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# The PE reader of the crash report is bytes only (no windows.h), so its test builds it without the PCH too.
set_source_files_properties(lifecycle/crash_report_pe.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# #60: plugin_manifest.cpp builds the login's nevr_plugins array with nlohmann-json;
# pure and PCH-free for the same reason as plugin_load_plan.cpp.
set_source_files_properties(ext/plugin_manifest.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# #432: asset_registry.cpp builds the login's nevr_assets array with nlohmann-json; same arrangement.
set_source_files_properties(patch/asset_registry.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(log/url_diagnostics.cpp server/bearer_reconnect_auth.cpp server/websocket_client.cpp server/websocket_frame.cpp server/protobuf_transport.cpp server/session_success_dispatch.cpp server/callback_unregistration.cpp server/session_unregister.cpp server/main_thread_handoff.cpp server/serverdb_uri.cpp server/telemetry_streamer.cpp server/upnp.cpp server/upnp_announce.cpp server/serverdb_token_wait.cpp server/gameserver.cpp server/gameserver_callbacks.cpp server/gameserver_telemetry.cpp server/gameserver_serverdb.cpp server/registration_envelope.cpp server/messages.cpp server/lobby_settings_relay.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# ws_bridge.cpp has no C-style casts (CPP-MINGW-ADDENDUM hard stop); keep it that way at compile time.
# The property is directory-scoped, so the test target that compiles the same file gets it too.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(compat/ws_bridge.cpp PROPERTIES COMPILE_OPTIONS "-Werror=old-style-cast")
endif()

# The signature gate (ADR 0010, #741, #924). Every build checks plugin signatures the same way: a run loads unsigned
# plugins unless it is started with -require-signed-plugins (src/runtime/ext/plugin_trust.cpp). This option marks the
# build as the plugin developers' build: the DLL embeds the NUL-bounded literal "NEVR-PLUGIN-TRUST dev" instead of
# "NEVR-PLUGIN-TRUST release", and tools/package_release.py refuses to package any DLL that does not say release.
# It does not change how a run checks plugins. No config key and no environment variable changes the mode of a run.
# It is also the build whose unsigned nevr-runtime.dll the host loads (ADR 0012), so every preset that makes a test DLL pair
# (mingw-plugin-dev, mingw-scenario) sets it; tools/tests/test_preset_unsigned_runtime.py pins that.
option(NEVR_ALLOW_UNSIGNED_PLUGINS "Mark the build as the plugin developers' build (never ship)" OFF)
if(NEVR_ALLOW_UNSIGNED_PLUGINS)
  set_source_files_properties(ext/plugin_trust.cpp ext/plugin_pins.cpp PROPERTIES COMPILE_DEFINITIONS NEVR_ALLOW_UNSIGNED_PLUGINS=1)
  # The host carries no NEVR-PLUGIN-TRUST literal, so it says the same in a literal of its own (host/host_identity.cpp).
  set_property(SOURCE host/host_identity.cpp APPEND PROPERTY COMPILE_DEFINITIONS NEVR_ALLOW_UNSIGNED_PLUGINS=1)
  message(STATUS "NEVR_ALLOW_UNSIGNED_PLUGINS=ON: BugSplat64.dll is marked as a plugin developer build (never ship)")
endif()
# The script-hook measurement option (ADR 0037, ADR 0038 rule 2; hook/script_hook_calls.h). Off by default and set only by the
# `mingw-measure` preset, which inherits `mingw-plugin-dev`: a measurement build is always a plugin-developer build, so its
# NEVR-PLUGIN-TRUST literal says dev and tools/package_release.py refuses to package it (ADR 0037 rule 5). A configure that
# asks for the option without NEVR_ALLOW_UNSIGNED_PLUGINS stops here. tools/internal/measureopt reads this block.
option(NEVR_MEASURE_SCRIPT_HOOKS "Count script-hook calls per window and name the variant script-hook-calls (measurement build, never ship)" OFF)
if(NEVR_MEASURE_SCRIPT_HOOKS)
  if(NOT NEVR_ALLOW_UNSIGNED_PLUGINS)
    message(FATAL_ERROR "NEVR_MEASURE_SCRIPT_HOOKS=ON needs NEVR_ALLOW_UNSIGNED_PLUGINS=ON (use the mingw-measure preset): a measurement build must carry NEVR-PLUGIN-TRUST dev so the release packaging refuses it")
  endif()
  add_compile_definitions(NEVR_MEASURE_SCRIPT_HOOKS=1)
  message(STATUS "NEVR_MEASURE_SCRIPT_HOOKS=ON: script-hook calls are counted and the variant is script-hook-calls (never ship)")
endif()
set_source_files_properties(ext/plugin_signature.cpp ext/plugin_tree.cpp ext/plugin_trust.cpp ext/plugin_pins.cpp ext/self_provenance.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# Scenario-test control endpoint (docs/design/2026-10-01-social-scenario-harness.md). It can inject
# messages into a live session, so it is OFF by default and only the mingw-scenario preset turns it
# on; `just verify` checks the release DLL carries none of its strings.
option(NEVR_SCENARIO_CONTROL "Compile the scenario-test control endpoint into nevr-runtime.dll (test builds only)" OFF)
if(NEVR_SCENARIO_CONTROL)
  target_sources(nevr_runtime PRIVATE scenario/scenario_control.cpp scenario/ability_probe.cpp)
  target_compile_definitions(nevr_runtime PRIVATE NEVR_SCENARIO_CONTROL=1)
  set_source_files_properties(scenario/scenario_control.cpp scenario/ability_probe.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
  message(STATUS "NEVR_SCENARIO_CONTROL=ON: nevr-runtime.dll carries the scenario control endpoint (test build)")
endif()

# The custom-map probes (src/runtime/probe/, docs/reference/maps-channel.md "Owner probes"): measurement code for the checks only the
# game can answer (P-RULES, P-SKEW, P-SUBLEVEL). They hook the game's level enable/disable and write the owner JSON's map pin, so
# they are OFF by default, need NEVR_ALLOW_UNSIGNED_PLUGINS (a probe runtime is a plugin-developer build, so the release packaging
# refuses it and the host that loads it is the dev host), and `just verify` checks the release DLL carries none of their strings.
# Configure a probe build with --preset mingw-plugin-dev -DNEVR_MAP_PROBES=ON.
option(NEVR_MAP_PROBES "Compile the custom-map probes into nevr-runtime.dll (probe builds only, never ship)" OFF)
if(NEVR_MAP_PROBES)
  if(NOT NEVR_ALLOW_UNSIGNED_PLUGINS)
    message(FATAL_ERROR "NEVR_MAP_PROBES=ON needs NEVR_ALLOW_UNSIGNED_PLUGINS=ON (use --preset mingw-plugin-dev): a probe build must carry NEVR-PLUGIN-TRUST dev so the release packaging refuses it")
  endif()
  set(_probe_sources probe/probe_logic.cpp probe/probe_module.cpp probe/probe_level_events.cpp probe/probe_rules.cpp
    probe/probe_skew.cpp probe/probe_sublevel.cpp)
  target_sources(nevr_runtime PRIVATE ${_probe_sources})
  target_compile_definitions(nevr_runtime PRIVATE NEVR_MAP_PROBES=1)
  set_source_files_properties(${_probe_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
  message(STATUS "NEVR_MAP_PROBES=ON: nevr-runtime.dll carries the custom-map probes (probe build, never ship)")
endif()

set_target_properties(nevr_runtime PROPERTIES
  OUTPUT_NAME "nevr-runtime"
  PREFIX ""
)

# The Details tab of nevr-runtime.dll and BugSplat64.dll (cmake/nevr_version_info.cmake; tools/pe_version_info.py
# reads it back).
nevr_add_version_info(nevr_runtime
  FILE_DESCRIPTION "nEVR runtime for Echo VR"
  ORIGINAL_FILENAME "nevr-runtime.dll"
  TYPE DLL)

# Disable specific warnings (MSVC only)
if(MSVC)
  target_compile_options(nevr_runtime PRIVATE /wd4251)
endif()

# ixwebsocket include path workaround: vcpkg adds include/ixwebsocket but
# headers use #include <ixwebsocket/...>, so we need the parent directory.
get_target_property(_ixws_includes ixwebsocket::ixwebsocket INTERFACE_INCLUDE_DIRECTORIES)
foreach(_dir ${_ixws_includes})
  get_filename_component(_parent_dir "${_dir}" DIRECTORY)
  target_include_directories(nevr_runtime SYSTEM PRIVATE "${_parent_dir}")
endforeach()

# MinGW: mbedTLS (ixwebsocket TLS backend) needs BCryptGenRandom from bcrypt.dll.
# Build a minimal import lib to avoid pulling in all bcrypt exports.
if(MINGW)
  add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/stubs"
    # dlltool names the archive's import-name symbol after the -l argument as given, so an absolute
    # path would put the build directory into the DLL: run it in the output directory with a bare name.
    COMMAND x86_64-w64-mingw32-dlltool -d "${CMAKE_CURRENT_SOURCE_DIR}/link/bcrypt_minimal.def" -l libbcrypt.a
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/stubs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/link/bcrypt_minimal.def"
    COMMENT "Generating minimal bcrypt import library for nevr_runtime"
  )
  add_custom_target(nevr_runtime_bcrypt_minimal DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a")
  add_dependencies(nevr_runtime nevr_runtime_bcrypt_minimal)
  target_link_libraries(nevr_runtime PRIVATE
    $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>
  )
endif()

if(MINGW)
  add_library(nevr_dbghelp_stubs STATIC link/dbghelp_stubs.cpp)
  target_compile_definitions(nevr_dbghelp_stubs PRIVATE PROTOBUF_STATIC_LIB)
  set_target_properties(nevr_dbghelp_stubs PROPERTIES
    OUTPUT_NAME "dbghelp"
    PREFIX "lib"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/stubs"
  )
  target_link_directories(nevr_runtime BEFORE PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/stubs")
  add_dependencies(nevr_runtime nevr_dbghelp_stubs)
endif()

if(MINGW)
  # N146 applies to the host (below), which keeps the stock BugSplat64.dll's image base. The runtime has a base of
  # its own, inside the range the one-file DLL occupied, so the loader never has to choose between the two
  # (tools/verify_pe_contract.py RUNTIME_IMAGE_BASE).
  target_link_options(nevr_runtime PRIVATE
    -Wl,--image-base=0x181000000
    -Wl,--allow-multiple-definition
  )
endif()

# ---------------------------------------------------------------------------------------------------------------
# The host: BugSplat64.dll (docs/adr/0008-bugsplat-host-and-nevr-runtime.md, docs/adr/0012-static-install-root.md).
#
# Only what must keep working when nevr-runtime.dll does not, and that rarely changes: the game-facing exports, the
# one detour on the game's main wrapper, the runtime loader, and the crash capture. It links MinHook and
# nlohmann_json and nothing else of the project: no nevr_core, no sockets, no TLS, no plugin loader
# (tools/verify_pe_contract.py pins its imports). It is built WITHOUT NEVR_HOST_TESTING.
# ---------------------------------------------------------------------------------------------------------------
add_library(nevr_host SHARED
  ${NEVR_HOST_UNITS}
  host/host_dllmain.cpp
  lifecycle/system_module_loader.cpp
  host/exports.def)
target_include_directories(nevr_host PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(nevr_host PRIVATE minhook nlohmann_json::nlohmann_json crypt32 advapi32)
set_target_properties(nevr_host PROPERTIES
  OUTPUT_NAME "BugSplat64"
  PREFIX ""
)
nevr_add_version_info(nevr_host
  FILE_DESCRIPTION "nEVR host for Echo VR"
  ORIGINAL_FILENAME "BugSplat64.dll"
  TYPE DLL)
if(MINGW)
  # N146: the stock BugSplat64.dll is linked with /BASE:0x180000000.
  # The game's D3D11/DXVK graphics DLLs fail to load when BugSplat64.dll
  # occupies a different address range.  Setting the same ImageBase fixes
  # the client-mode window-not-rendering bug.
  target_link_options(nevr_host PRIVATE -Wl,--image-base=0x180000000)
endif()
# The runtime is loaded from the host's directory at the rendezvous, never linked: build it with the host so a
# build tree always holds the matched pair.
add_dependencies(nevr_host nevr_runtime)

# XPID patch unit tests — validates byte constants and address sanity.
if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(GTest_FOUND)
    include(GoogleTest)
    add_executable(test_game_image_guard
      tests/test_game_image_guard.cpp
      lifecycle/game_image_guard.cpp)
    set_source_files_properties(tests/test_game_image_guard.cpp lifecycle/game_image_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_game_image_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_game_image_guard PRIVATE GTest::gtest)
    gtest_discover_tests(test_game_image_guard DISCOVERY_MODE PRE_TEST)

    # The host <-> runtime descriptor (core/runtime_abi.h): header-only validators that BugSplat64.dll
    # runs on nevr-runtime.dll's descriptor, and nevr-runtime.dll on the host's context.
    add_executable(test_runtime_abi tests/test_runtime_abi.cpp)
    set_source_files_properties(tests/test_runtime_abi.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_runtime_abi PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_runtime_abi PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_runtime_abi DISCOVERY_MODE PRE_TEST)

    # The guard behind every export entry of nevr-runtime.dll (lifecycle/export_guard.h): header-only.
    add_executable(test_runtime_export_guard tests/test_runtime_export_guard.cpp)
    set_source_files_properties(tests/test_runtime_export_guard.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_runtime_export_guard PRIVATE -Werror)
    target_include_directories(test_runtime_export_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_runtime_export_guard PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_runtime_export_guard DISCOVERY_MODE PRE_TEST)

    # The code the stable BugSplat64.dll host runs behind its DllMain and its exports
    # (runtime/host/, docs/adr/0008-bugsplat-host-and-nevr-runtime.md): the diagnostic
    # recorder, the minidump capture, the runtime load/validate state machine and the
    # GameMainWrapper rendezvous. It is a static library of its own so the tests
    # drive the same units nevr_host links into BugSplat64.dll, not a copy of them (the same source files, built
    # here with the test seams).
    find_package(nlohmann_json CONFIG REQUIRED)
    add_library(nevr_host_core STATIC ${NEVR_HOST_UNITS})
    target_compile_options(nevr_host_core PRIVATE -Werror)
    target_include_directories(nevr_host_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
    # The host units carry test seams (RuntimeRendezvous::Seams, SetEmitLoadFailureForTest, the emit
    # sink) that exist only under NEVR_HOST_TESTING. This library is built for the tests alone; the
    # target that builds the host into BugSplat64.dll (nevr_host) must not define it
    # (tools/tests/test_host_test_seams.py).
    target_compile_definitions(nevr_host_core PUBLIC NEVR_HOST_TESTING)
    target_link_libraries(nevr_host_core PUBLIC minhook nlohmann_json::nlohmann_json crypt32 advapi32)

    # Attach-time MinHook proof gate for the BugSplat64.dll / nevr-runtime.dll split
    # (docs/adr/0008-bugsplat-host-and-nevr-runtime.md, "Proof gate").
    # The host (the production host units behind a shim, built as BugSplat64.dll) validates the game image and the
    # real GameMainWrapper prologue and installs ONE MinHook detour from
    # DLL_PROCESS_ATTACH; it loads the versioned runtime (core/runtime_abi.h) on
    # the first rendezvous call. test_bootstrap_attach.exe drives twelve
    # dynamic-load child scenarios; test_bootstrap_attach_static.exe imports the
    # host statically, as echovr.exe does, so attach runs before main.
    set(BOOTSTRAP_ATTACH_DIR "${CMAKE_BINARY_DIR}/bin/bootstrap-attach")
    set(BOOTSTRAP_ATTACH_FIXTURE_DIR "${BOOTSTRAP_ATTACH_DIR}/fixtures")

    function(bootstrap_attach_output target directory)
      set_target_properties(${target} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${directory}"
        RUNTIME_OUTPUT_DIRECTORY "${directory}"
        LIBRARY_OUTPUT_DIRECTORY "${directory}")
      target_compile_options(${target} PRIVATE -Werror)
      target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    endfunction()

    # The host of the gate is the production host units (nevr_host_core) behind a shim DllMain.
    add_library(test_bootstrap_attach_host SHARED tests/bootstrap_attach/host_shim.cpp)
    target_link_libraries(test_bootstrap_attach_host PRIVATE nevr_host_core)
    set_target_properties(test_bootstrap_attach_host PROPERTIES
      PREFIX "" OUTPUT_NAME "BugSplat64")
    bootstrap_attach_output(test_bootstrap_attach_host "${BOOTSTRAP_ATTACH_DIR}")

    # One nevr-runtime.dll per fixture directory; the variant is a compile definition.
    function(add_bootstrap_attach_fixture target fixture_dir)
      add_library(${target} SHARED tests/bootstrap_attach/runtime_probe.cpp)
      target_link_libraries(${target} PRIVATE minhook)
      set_target_properties(${target} PROPERTIES PREFIX "" OUTPUT_NAME "nevr-runtime")
      bootstrap_attach_output(${target} "${BOOTSTRAP_ATTACH_FIXTURE_DIR}/${fixture_dir}")
      if(ARGN)
        target_compile_definitions(${target} PRIVATE ${ARGN})
      endif()
    endfunction()

    add_bootstrap_attach_fixture(test_bootstrap_attach_runtime_good good)
    add_bootstrap_attach_fixture(test_bootstrap_attach_runtime_bad_version bad-version
      BOOTSTRAP_PROBE_BAD_VERSION)
    add_bootstrap_attach_fixture(test_bootstrap_attach_runtime_init_failure init-failure
      BOOTSTRAP_PROBE_INIT_FAILURE)
    add_bootstrap_attach_fixture(test_bootstrap_attach_runtime_reenter_init reenter-init
      BOOTSTRAP_PROBE_REENTER_INIT)
    add_bootstrap_attach_fixture(test_bootstrap_attach_runtime_slow_init slow-init
      BOOTSTRAP_PROBE_SLOW_INIT)

    add_library(test_bootstrap_attach_runtime_missing_entry SHARED
      tests/bootstrap_attach/runtime_missing_entry.cpp)
    set_target_properties(test_bootstrap_attach_runtime_missing_entry PROPERTIES
      PREFIX "" OUTPUT_NAME "nevr-runtime")
    bootstrap_attach_output(test_bootstrap_attach_runtime_missing_entry
      "${BOOTSTRAP_ATTACH_FIXTURE_DIR}/missing-entry")

    set(BOOTSTRAP_BAD_IMAGE
      "${BOOTSTRAP_ATTACH_FIXTURE_DIR}/bad-image/nevr-runtime.dll")
    add_custom_command(OUTPUT "${BOOTSTRAP_BAD_IMAGE}"
      COMMAND ${CMAKE_COMMAND} -E make_directory
        "${BOOTSTRAP_ATTACH_FIXTURE_DIR}/bad-image"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/bootstrap_attach/runtime_bad_image.txt"
        "${BOOTSTRAP_BAD_IMAGE}"
      DEPENDS tests/bootstrap_attach/runtime_bad_image.txt
      VERBATIM)
    add_custom_target(test_bootstrap_attach_bad_image ALL
      DEPENDS "${BOOTSTRAP_BAD_IMAGE}")

    add_executable(test_bootstrap_attach_static tests/bootstrap_attach/attach_test.cpp)
    target_compile_definitions(test_bootstrap_attach_static PRIVATE BOOTSTRAP_PROBE_STATIC_IMPORT)
    target_link_libraries(test_bootstrap_attach_static PRIVATE test_bootstrap_attach_host
      nlohmann_json::nlohmann_json)
    bootstrap_attach_output(test_bootstrap_attach_static "${BOOTSTRAP_ATTACH_DIR}")

    add_executable(test_bootstrap_attach tests/bootstrap_attach/attach_test.cpp)
    target_link_libraries(test_bootstrap_attach PRIVATE nlohmann_json::nlohmann_json)
    bootstrap_attach_output(test_bootstrap_attach "${BOOTSTRAP_ATTACH_DIR}")
    add_dependencies(test_bootstrap_attach
      test_bootstrap_attach_host
      test_bootstrap_attach_static
      test_bootstrap_attach_runtime_good
      test_bootstrap_attach_runtime_bad_version
      test_bootstrap_attach_runtime_init_failure
      test_bootstrap_attach_runtime_reenter_init
      test_bootstrap_attach_runtime_slow_init
      test_bootstrap_attach_runtime_missing_entry
      test_bootstrap_attach_bad_image)

    add_executable(test_host_json tests/test_host_json.cpp)
    set_source_files_properties(tests/test_host_json.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_host_json PRIVATE -Werror)
    target_link_libraries(test_host_json PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_json DISCOVERY_MODE PRE_TEST)

    # The one console line the host writes when it stops the game or leaves it running without the runtime (#1252).
    add_executable(test_host_stop_line tests/test_host_stop_line.cpp)
    target_compile_options(test_host_stop_line PRIVATE -Werror)
    target_link_libraries(test_host_stop_line PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_stop_line DISCOVERY_MODE PRE_TEST)

    # The console sink's colour rule: escapes only when stderr is a terminal (log/console_color_rules.h, header-only).
    add_executable(test_console_color_rules tests/test_console_color_rules.cpp)
    set_source_files_properties(tests/test_console_color_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_console_color_rules PRIVATE -Werror)
    target_include_directories(test_console_color_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_console_color_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_console_color_rules DISCOVERY_MODE PRE_TEST)

    add_executable(test_bootstrap_diagnostics tests/test_bootstrap_diagnostics.cpp)
    target_compile_options(test_bootstrap_diagnostics PRIVATE -Werror)
    target_link_libraries(test_bootstrap_diagnostics PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_bootstrap_diagnostics DISCOVERY_MODE PRE_TEST)

    add_executable(test_host_crash_capture tests/test_host_crash_capture.cpp)
    target_compile_options(test_host_crash_capture PRIVATE -Werror)
    target_link_libraries(test_host_crash_capture PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_crash_capture DISCOVERY_MODE PRE_TEST)

    add_executable(test_host_runtime_load tests/test_host_runtime_load.cpp)
    target_compile_options(test_host_runtime_load PRIVATE -Werror)
    target_link_libraries(test_host_runtime_load PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_runtime_load DISCOVERY_MODE PRE_TEST)

    add_executable(test_host_rendezvous tests/test_host_rendezvous.cpp)
    target_compile_options(test_host_rendezvous PRIVATE -Werror)
    target_link_libraries(test_host_rendezvous PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_rendezvous DISCOVERY_MODE PRE_TEST)

    # The host's verdict on nevr-runtime.dll (ADR 0012 step 3, #854): the decision table and the detour over real
    # staged files, signed by tools/gen_plugin_signature_fixtures.py (NEVR_SIGFIX_DIR; the rendezvous runtime
    # stand-in is the file it signs).
    add_executable(test_host_runtime_verify tests/test_host_runtime_verify.cpp)
    target_compile_options(test_host_runtime_verify PRIVATE -Werror)
    target_link_libraries(test_host_runtime_verify PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_runtime_verify DISCOVERY_MODE PRE_TEST)

    # Self-update's swap at start (ADR 0024, section 4; #2104): the lock, the vocabulary, the journal and its recovery,
    # over real files in a temporary nevr root and the signed fixtures of NEVR_SIGFIX_DIR.
    add_executable(test_host_update_swap tests/test_host_update_swap.cpp)
    target_compile_options(test_host_update_swap PRIVATE -Werror)
    target_link_libraries(test_host_update_swap PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_update_swap DISCOVERY_MODE PRE_TEST)

    # The host's sixteen export thunks: the shipped file (host/runtime_exports.cpp) is one of the host units the
    # library holds, and the test pulls it from there.
    add_executable(test_host_exports tests/test_host_exports.cpp)
    set_source_files_properties(tests/test_host_exports.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_host_exports PRIVATE -Werror)
    target_link_libraries(test_host_exports PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_exports DISCOVERY_MODE PRE_TEST)

    add_executable(test_host_minidump tests/test_host_minidump.cpp)
    target_compile_options(test_host_minidump PRIVATE -Werror)
    target_include_directories(test_host_minidump PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_host_minidump PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_minidump DISCOVERY_MODE PRE_TEST)

    # Crash harness: a BugSplat64.dll shim (the production host objects behind the real
    # mangled createReport export, plus runtime-load test seams) and child scenarios that
    # fault through it.
    set(HOST_CRASH_DIR "${CMAKE_BINARY_DIR}/bin/host-crash")
    set(HOST_CRASH_FIXTURE_DIR "${HOST_CRASH_DIR}/fixtures")

    function(host_crash_output target directory)
      set_target_properties(${target} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${directory}"
        RUNTIME_OUTPUT_DIRECTORY "${directory}"
        LIBRARY_OUTPUT_DIRECTORY "${directory}")
      target_compile_options(${target} PRIVATE -Werror)
      target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    endfunction()

    add_library(test_host_crash_shim SHARED
      tests/host_crash/shim.cpp
      "tests/host_crash/shim.def")
    target_link_libraries(test_host_crash_shim PRIVATE nevr_host_core)
    # BugSplat_createReport is defined in nevr_host_core (host/minidmp_sender_exports.cpp, the shipped file) and
    # only named by shim.def, which does not make the linker take an archive member: ask for it.
    target_link_options(test_host_crash_shim PRIVATE -Wl,--undefined=BugSplat_createReport)
    set_target_properties(test_host_crash_shim PROPERTIES PREFIX "" OUTPUT_NAME "BugSplat64")
    host_crash_output(test_host_crash_shim "${HOST_CRASH_DIR}")

    function(add_host_crash_fixture target fixture_dir)
      add_library(${target} SHARED tests/host_crash/runtime_fixture.cpp)
      set_target_properties(${target} PROPERTIES PREFIX "" OUTPUT_NAME "nevr-runtime")
      host_crash_output(${target} "${HOST_CRASH_FIXTURE_DIR}/${fixture_dir}")
      if(ARGN)
        target_compile_definitions(${target} PRIVATE ${ARGN})
      endif()
    endfunction()

    add_host_crash_fixture(test_host_crash_runtime_good good)
    add_host_crash_fixture(test_host_crash_runtime_bad_version bad-version
      HOST_CRASH_BAD_VERSION)
    add_host_crash_fixture(test_host_crash_runtime_init_failure init-failure
      HOST_CRASH_INIT_FAILURE)

    add_library(test_host_crash_runtime_missing_entry SHARED
      tests/host_crash/runtime_missing_entry.cpp)
    set_target_properties(test_host_crash_runtime_missing_entry PROPERTIES
      PREFIX "" OUTPUT_NAME "nevr-runtime")
    host_crash_output(test_host_crash_runtime_missing_entry
      "${HOST_CRASH_FIXTURE_DIR}/missing-entry")

    add_executable(test_host_crash tests/host_crash/host_crash_test.cpp)
    target_link_libraries(test_host_crash PRIVATE nlohmann_json::nlohmann_json)
    host_crash_output(test_host_crash "${HOST_CRASH_DIR}")
    add_dependencies(test_host_crash
      test_host_crash_shim
      test_host_crash_runtime_good
      test_host_crash_runtime_bad_version
      test_host_crash_runtime_init_failure
      test_host_crash_runtime_missing_entry)

    # Early GameMainWrapper rendezvous harness for the BugSplat64.dll / nevr-runtime.dll
    # split (docs/adr/0008-bugsplat-host-and-nevr-runtime.md, "Decision: the rendezvous is
    # the game's main wrapper"). The host shim (BugSplat64.dll) calls the production host
    # entry points: one detour from DLL_PROCESS_ATTACH, then the sibling nevr-runtime.dll loads on
    # the first call. test_rendezvous.exe drives valid / missing / reenter / bad-prologue
    # child scenarios plus the NEVR_SetGameModule external contract.
    set(RENDEZVOUS_DIR "${CMAKE_BINARY_DIR}/bin/rendezvous")
    set(RENDEZVOUS_FIXTURE_DIR "${RENDEZVOUS_DIR}/fixtures")

    function(rendezvous_output target directory)
      set_target_properties(${target} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${directory}"
        RUNTIME_OUTPUT_DIRECTORY "${directory}"
        LIBRARY_OUTPUT_DIRECTORY "${directory}")
      target_compile_options(${target} PRIVATE -Werror)
      target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    endfunction()

    add_library(test_rendezvous_host SHARED tests/rendezvous/host_shim.cpp)
    target_link_libraries(test_rendezvous_host PRIVATE nevr_host_core)
    set_target_properties(test_rendezvous_host PROPERTIES PREFIX "" OUTPUT_NAME "BugSplat64")
    rendezvous_output(test_rendezvous_host "${RENDEZVOUS_DIR}")

    # One nevr-runtime.dll per fixture directory; the variant is a compile definition.
    function(add_rendezvous_fixture target fixture_dir)
      add_library(${target} SHARED tests/rendezvous/runtime_fixture.cpp)
      set_target_properties(${target} PROPERTIES PREFIX "" OUTPUT_NAME "nevr-runtime")
      rendezvous_output(${target} "${RENDEZVOUS_FIXTURE_DIR}/${fixture_dir}")
      if(ARGN)
        target_compile_definitions(${target} PRIVATE ${ARGN})
      endif()
    endfunction()

    add_rendezvous_fixture(test_rendezvous_runtime_good good)
    add_rendezvous_fixture(test_rendezvous_runtime_reenter reenter-init
      RENDEZVOUS_PROBE_REENTER_INIT)

    add_executable(test_rendezvous tests/rendezvous/rendezvous_test.cpp)
    target_link_libraries(test_rendezvous PRIVATE nlohmann_json::nlohmann_json)
    rendezvous_output(test_rendezvous "${RENDEZVOUS_DIR}")
    add_dependencies(test_rendezvous
      test_rendezvous_host
      test_rendezvous_runtime_good
      test_rendezvous_runtime_reenter)

    # #20: the export tracer. The thunk is assembly, so this test runs it (under Wine in test-auth-unit):
    # forwarded register, stack and float arguments, results, nesting, exceptions, threads.
    add_executable(test_export_trace
      tests/test_export_trace.cpp
      hook/export_trace_thunk.cpp
      hook/export_tracer.cpp)
    set_source_files_properties(tests/test_export_trace.cpp hook/export_trace_thunk.cpp hook/export_tracer.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_export_trace PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_export_trace PRIVATE GTest::gtest GTest::gtest_main)
    # A stand-in module the test loads: named pnsrad.dll (the tracer identifies a platform DLL by file name),
    # with a code export and a data export, in its own directory next to the test.
    add_library(nevr_export_trace_fixture MODULE tests/export_trace_fixture.cpp)
    set_target_properties(nevr_export_trace_fixture PROPERTIES PREFIX "" OUTPUT_NAME "pnsrad"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/export-trace-fixture"
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/export-trace-fixture")
    set_source_files_properties(tests/export_trace_fixture.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    add_dependencies(test_export_trace nevr_export_trace_fixture)
    gtest_discover_tests(test_export_trace DISCOVERY_MODE PRE_TEST)

    add_executable(test_system_module_loader
      tests/test_system_module_loader.cpp
      lifecycle/system_module_loader.cpp)
    set_source_files_properties(tests/test_system_module_loader.cpp lifecycle/system_module_loader.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_system_module_loader PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_system_module_loader PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_system_module_loader DISCOVERY_MODE PRE_TEST)

    add_executable(test_login_redirect_override
      tests/test_login_redirect_override.cpp
      lifecycle/login_redirect_override.cpp)
    set_source_files_properties(tests/test_login_redirect_override.cpp lifecycle/login_redirect_override.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_login_redirect_override PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_login_redirect_override PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_login_redirect_override DISCOVERY_MODE PRE_TEST)

    add_executable(test_websocket_frame
      tests/test_websocket_frame.cpp
      server/websocket_frame.cpp)
    set_source_files_properties(tests/test_websocket_frame.cpp server/websocket_frame.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_websocket_frame PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_websocket_frame PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_websocket_frame DISCOVERY_MODE PRE_TEST)

    # test_registration_roundtrip.cpp (#46): the registration against a local fake ServerDB.
    add_executable(test_protobuf_transport
      tests/test_protobuf_transport.cpp
      tests/test_registration_roundtrip.cpp
      server/registration_envelope.cpp
      server/protobuf_transport.cpp
      server/websocket_frame.cpp
      log/url_diagnostics.cpp
      server/websocket_client.cpp)
    set_source_files_properties(tests/test_protobuf_transport.cpp tests/test_registration_roundtrip.cpp server/registration_envelope.cpp server/installed_levels.cpp server/protobuf_transport.cpp log/url_diagnostics.cpp server/websocket_client.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_protobuf_transport PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_protobuf_transport PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_protobuf_transport PRIVATE GTest::gtest GTest::gtest_main nevr_api ixwebsocket::ixwebsocket CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_protobuf_transport nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_protobuf_transport PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_protobuf_transport DISCOVERY_MODE PRE_TEST)

    # Issue #39: the bearer header presented on ixwebsocket's automatic reconnect,
    # driven against a scripted loopback upgrade server.
    # #114: BearerReconnectAuth (the telemetry socket's equivalent) rides in this executable.
    add_executable(test_websocket_client_auth
      tests/test_websocket_client_auth.cpp
      server/bearer_reconnect_auth.cpp
      server/websocket_client.cpp
      server/websocket_frame.cpp
      log/url_diagnostics.cpp)
    set_source_files_properties(tests/test_websocket_client_auth.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_websocket_client_auth PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_websocket_client_auth PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_websocket_client_auth PRIVATE
      GTest::gtest GTest::gtest_main ixwebsocket::ixwebsocket CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_websocket_client_auth nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_websocket_client_auth PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_websocket_client_auth DISCOVERY_MODE PRE_TEST)

    # test_gpu_hung_notice.cpp (#553, header-only policy) rides in this executable, so the existing
    # url-diagnostics loop in `just test-auth-unit` runs it with no recipe change.
    # test_game_data_notice.cpp (#960, header-only policy) rides here too.
    add_executable(test_url_diagnostics
      tests/test_url_diagnostics.cpp
      tests/test_gpu_hung_notice.cpp
      tests/test_game_data_notice.cpp
      log/url_diagnostics.cpp
      log/runtime_adapter_note.cpp)
    set_source_files_properties(tests/test_url_diagnostics.cpp tests/test_gpu_hung_notice.cpp
      tests/test_game_data_notice.cpp log/url_diagnostics.cpp log/runtime_adapter_note.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_url_diagnostics PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_url_diagnostics PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl)
    gtest_discover_tests(test_url_diagnostics DISCOVERY_MODE PRE_TEST)

    # test_main_thread_handoff.cpp (GH #44) rides in this executable, so the
    # existing `just test-auth-unit` loop runs it with no recipe change.

    # Issue #41: the ServerDB URI builder (percent-encoded query) — pure, curl only.
    # test_failure_detail.cpp (#35, header-only failure_detail.h) rides in this executable.
    # test_boot_replay.cpp (#5, header-only log/boot_lines.h and log/boot_replay.h) rides in this executable.
    add_executable(test_serverdb_uri
      tests/test_serverdb_uri.cpp
      tests/test_failure_detail.cpp
      tests/test_boot_replay.cpp
      tests/test_login_session.cpp
      server/serverdb_uri.cpp
      log/url_diagnostics.cpp)
    set_source_files_properties(tests/test_serverdb_uri.cpp tests/test_failure_detail.cpp tests/test_boot_replay.cpp tests/test_login_session.cpp server/serverdb_uri.cpp log/url_diagnostics.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_serverdb_uri PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_serverdb_uri PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl)
    gtest_discover_tests(test_serverdb_uri DISCOVERY_MODE PRE_TEST)

    # #990: the installed levels read from the package manifests (installed_levels.cpp: std and zstd only).
    add_executable(test_installed_levels
      tests/test_installed_levels.cpp
      server/installed_levels.cpp
      server/registration_envelope.cpp
      patch/asset_registry.cpp)
    set_source_files_properties(tests/test_installed_levels.cpp server/installed_levels.cpp server/registration_envelope.cpp
      patch/asset_registry.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_installed_levels PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_installed_levels PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main zstd::libzstd
      nlohmann_json::nlohmann_json nevr_api)
    gtest_discover_tests(test_installed_levels DISCOVERY_MODE PRE_TEST)

    # #1246: the server launcher's run-log selection and console line (launcher/server_log.h, header-only) and the run ID format
    # it shares with the runtime (core/run_id.h). The launcher's own window is not driven here: this is the pure part.
    add_executable(test_server_log tests/test_server_log.cpp)
    set_source_files_properties(tests/test_server_log.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_log PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_server_log DISCOVERY_MODE PRE_TEST)

    # The stub LibOVRPlatform64_1.dll (src/libovr-stub): loaded under Wine, its export table held to exports.def (copied beside the test)
    # and the answers pnsovr.dll branches on.
    add_executable(test_libovr_stub tests/test_libovr_stub.cpp)
    set_source_files_properties(tests/test_libovr_stub.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_libovr_stub PRIVATE -Werror)
    target_link_libraries(test_libovr_stub PRIVATE GTest::gtest GTest::gtest_main)
    add_dependencies(test_libovr_stub LibOVRPlatform64_1)
    add_custom_command(TARGET test_libovr_stub POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/src/libovr-stub/exports.def
        $<TARGET_FILE_DIR:test_libovr_stub>/libovr_stub_exports.def)
    gtest_discover_tests(test_libovr_stub DISCOVERY_MODE PRE_TEST WORKING_DIRECTORY $<TARGET_FILE_DIR:test_libovr_stub>)

    # core/update/core_ffi.cpp with the install core's C ABI replaced by recording fakes (the Rust core is not linked here):
    # which entry point each wrapper calls, the error text it reports, and what it frees and closes.
    add_executable(test_core_ffi tests/core_ffi_test.cpp ../core/update/core_ffi.cpp)
    set_source_files_properties(tests/core_ffi_test.cpp ../core/update/core_ffi.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_core_ffi PRIVATE -Werror)
    target_compile_definitions(test_core_ffi PRIVATE NEVR_UPDATE_CORE_LINKED=1)
    target_include_directories(test_core_ffi PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR})
    target_link_libraries(test_core_ffi PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_core_ffi DISCOVERY_MODE PRE_TEST)

    # The server launcher's helpers (launcher/launcher_core.h, header-only): the argument quoting held to CommandLineToArgvW,
    # the logs folder listing and the run-log follower. main() stays in the launcher; this is the part that decides.
    add_executable(test_launcher_core tests/test_launcher_core.cpp)
    set_source_files_properties(tests/test_launcher_core.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_launcher_core PRIVATE -Werror)
    target_include_directories(test_launcher_core PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_launcher_core PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json shell32)
    gtest_discover_tests(test_launcher_core DISCOVERY_MODE PRE_TEST)

    # #990, #996: the capture header's game type is the settings JSON's gametype, else the lobby type (telemetry_game_type.cpp).
    add_executable(test_telemetry_game_type tests/test_telemetry_game_type.cpp server/telemetry_game_type.cpp)
    set_source_files_properties(tests/test_telemetry_game_type.cpp server/telemetry_game_type.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_telemetry_game_type PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_telemetry_game_type PRIVATE GTest::gtest GTest::gtest_main nevr_api
      nevr::plugin_sdk nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_telemetry_game_type DISCOVERY_MODE PRE_TEST)

    # #2099: the per-player stats read at the game writer's offsets (telemetry_snapshot.h). Plain checks, no gtest.
    add_executable(test_telemetry_stats tests/telemetry_stats_test.cpp)
    target_include_directories(test_telemetry_stats PRIVATE ${CMAKE_SOURCE_DIR}/src)
    add_test(NAME test_telemetry_stats COMMAND test_telemetry_stats)

    # #2110: the yield phase of CSpinWait::WaitForValue (patch/spin_wait_rules.h). Plain checks, no gtest.
    add_executable(test_spin_wait_rules tests/spin_wait_rules_test.cpp)
    target_include_directories(test_spin_wait_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    add_test(NAME test_spin_wait_rules COMMAND test_spin_wait_rules)

    # The session game type store: each store returns the type it replaces (lifecycle/arena_round_time.cpp).
    add_executable(test_arena_round_time tests/test_arena_round_time.cpp lifecycle/arena_round_time.cpp)
    set_source_files_properties(tests/test_arena_round_time.cpp lifecycle/arena_round_time.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_arena_round_time PRIVATE NEVR_ARENA_ROUND_TIME_TESTING)
    target_include_directories(test_arena_round_time PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_arena_round_time PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_arena_round_time DISCOVERY_MODE PRE_TEST)

    # The CJson_GetFloat detour answers round_time with the game's own value for every session, unless config.yaml
    # sets arena.round_time (lifecycle/arena_rules_hook.cpp).
    add_executable(test_arena_rules_hook tests/test_arena_rules_hook.cpp lifecycle/arena_rules_hook.cpp
      lifecycle/arena_round_time.cpp)
    set_source_files_properties(tests/test_arena_rules_hook.cpp lifecycle/arena_rules_hook.cpp
      lifecycle/arena_round_time.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_arena_rules_hook PRIVATE NEVR_ARENA_ROUND_TIME_TESTING)
    target_include_directories(test_arena_rules_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_arena_rules_hook PRIVATE GTest::gtest GTest::gtest_main nevr_core
      nlohmann_json::nlohmann_json nevr::plugin_sdk)
    gtest_discover_tests(test_arena_rules_hook DISCOVERY_MODE PRE_TEST)

    # Load timing records: the level_load and boot_timing records and the LoadLevel wrapper (runtime/hook/load_timing_rules.h), also
    # compiled by the Quest host tests.
    add_executable(test_load_timing_rules tests/load_timing_rules_test.cpp)
    set_source_files_properties(tests/load_timing_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_load_timing_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_load_timing_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_load_timing_rules DISCOVERY_MODE PRE_TEST)

    # docs/adr/0048 decision 5: the config-alias detour (content/config_alias_hook.cpp) against a stub of the game's lookup
    # and a fake game context, built without its install half (NEVR_CONFIG_ALIAS_HOOK_TESTING), beside the arena override
    # the precedence line lives in (lifecycle/arena_rules_hook.cpp). Nothing is hooked.
    set(_config_alias_hook_test_sources tests/test_config_alias_hook.cpp content/config_alias_hook.cpp
      lifecycle/arena_rules_hook.cpp)
    add_executable(test_config_alias_hook ${_config_alias_hook_test_sources})
    set_source_files_properties(${_config_alias_hook_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_config_alias_hook PRIVATE NEVR_CONFIG_ALIAS_HOOK_TESTING)
    target_include_directories(test_config_alias_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_config_alias_hook PRIVATE GTest::gtest GTest::gtest_main nevr_core
      nlohmann_json::nlohmann_json nevr::plugin_sdk)
    gtest_discover_tests(test_config_alias_hook DISCOVERY_MODE PRE_TEST)

    # #1423: AI bots on a dedicated server: the settings rewrite, the request, the schedule and the sites (server_bots.h).
    add_executable(test_join_hold tests/test_join_hold.cpp)
    # join_hold.h reaches the map hold (core/map_server_hold.h), so the test links its implementation.
    target_sources(test_join_hold PRIVATE "${CMAKE_SOURCE_DIR}/src/core/map_server_hold.cpp")
    set_source_files_properties(tests/test_join_hold.cpp "${CMAKE_SOURCE_DIR}/src/core/map_server_hold.cpp" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_join_hold PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_join_hold PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_join_hold DISCOVERY_MODE PRE_TEST)
    # The dedicated server's maps hold: map_hold.cpp and join_hold.cpp run for real, with a fake clock and broadcaster send. The hooks
    # are never installed; join_hold.cpp's two game-facing symbols are stubbed in the test.
    set(_map_hold_test_sources tests/test_map_hold.cpp server/map_hold.cpp server/join_hold.cpp hook/hook_guard.cpp
      "${CMAKE_SOURCE_DIR}/src/core/map_server_hold.cpp")
    add_executable(test_map_hold ${_map_hold_test_sources})
    set_source_files_properties(${_map_hold_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_map_hold PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_map_hold PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_map_hold PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core nevr::plugin_sdk)
    gtest_discover_tests(test_map_hold DISCOVERY_MODE PRE_TEST)
    # The PC map channel's own decisions (content/map_channel_rules.h) over the real fetch queue.
    set(_map_channel_rules_test_sources tests/test_map_channel_rules.cpp "${CMAKE_SOURCE_DIR}/src/core/map_fetch_queue.cpp")
    add_executable(test_map_channel_rules ${_map_channel_rules_test_sources})
    set_source_files_properties(${_map_channel_rules_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_map_channel_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_map_channel_rules PRIVATE GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json nevr::plugin_sdk)
    gtest_discover_tests(test_map_channel_rules DISCOVERY_MODE PRE_TEST)
    # PLAN-v5 R6-a-2b: the session-start hold's rules (server/session_demand_rules.h) and the frame reader they read (game_type_table.h).
    add_executable(test_session_demand_rules tests/test_session_demand_rules.cpp)
    set_source_files_properties(tests/test_session_demand_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_session_demand_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_session_demand_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk
      nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_session_demand_rules DISCOVERY_MODE PRE_TEST)
    add_executable(test_server_bots tests/test_server_bots.cpp)
    set_source_files_properties(tests/test_server_bots.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_bots PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_bots PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk
      nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_server_bots DISCOVERY_MODE PRE_TEST)
    # #1422: a server's match team size, its two checked-patch sites driven on buffers (server_team_size.h).
    add_executable(test_server_team_size tests/test_server_team_size.cpp)
    set_source_files_properties(tests/test_server_team_size.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_team_size PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_team_size PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_server_team_size DISCOVERY_MODE PRE_TEST)

    # #2109: a server's frame wait (raw pings answered as they arrive, never an early return) and the overrun delta-time
    # patch's site and gate, driven on a fake clock and a fake socket (header-only patch/server_frame_wait.h), and the
    # Env the server runs it on over a real UDP socket on the loopback (patch/server_frame_wait_env.h).
    add_executable(test_server_frame_wait tests/test_server_frame_wait.cpp tests/test_server_frame_wait_socket.cpp)
    set_source_files_properties(tests/test_server_frame_wait.cpp tests/test_server_frame_wait_socket.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_frame_wait PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_frame_wait PRIVATE GTest::gtest GTest::gtest_main ws2_32)
    gtest_discover_tests(test_server_frame_wait DISCOVERY_MODE PRE_TEST)

    # #1774 P13: the allow_incoming detour on CBroadcaster::Initialize, under MinHook on a 15-parameter stand-in.
    add_executable(test_broadcaster_allow_incoming tests/test_broadcaster_allow_incoming.cpp
      patch/broadcaster_allow_incoming.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_broadcaster_allow_incoming.cpp patch/broadcaster_allow_incoming.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_broadcaster_allow_incoming PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_broadcaster_allow_incoming PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_broadcaster_allow_incoming PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_broadcaster_allow_incoming DISCOVERY_MODE PRE_TEST)

    # Peer timeout logging (patch/peer_timeout_log_rules.h): the server's communication-timeout line and the client's
    # in-game send state and no-send warning. Pure rules, no game memory.
    add_executable(test_peer_timeout_log tests/peer_timeout_log_rules_test.cpp)
    set_source_files_properties(tests/peer_timeout_log_rules_test.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_peer_timeout_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_peer_timeout_log PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_peer_timeout_log DISCOVERY_MODE PRE_TEST)

    # The communication-timeout call site per binary (patch/peer_timeout_log_targets.h): the table's bytes decode to its addresses.
    add_executable(test_peer_timeout_log_targets tests/peer_timeout_log_targets_test.cpp)
    set_source_files_properties(tests/peer_timeout_log_targets_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_peer_timeout_log_targets PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_peer_timeout_log_targets PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_peer_timeout_log_targets DISCOVERY_MODE PRE_TEST)

    # #1139: the render_config model against a fake game image (patch/render_config.h; no Windows call).
    add_executable(test_render_config tests/test_render_config.cpp patch/render_config.cpp)
    set_source_files_properties(tests/test_render_config.cpp patch/render_config.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_render_config PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_render_config PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_render_config DISCOVERY_MODE PRE_TEST)

    # #1419: the GPU score rule (patch/gpu_score.h; no Windows call).
    add_executable(test_gpu_score tests/test_gpu_score.cpp patch/gpu_score.cpp)
    set_source_files_properties(tests/test_gpu_score.cpp patch/gpu_score.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_gpu_score PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_gpu_score PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_gpu_score DISCOVERY_MODE PRE_TEST)

    # #600: the script guards (runtime/combat/script_guard.h) through the script hook table, on a fake heal script.
    add_executable(test_script_guard tests/test_script_guard.cpp combat/script_guard.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)
    set_source_files_properties(tests/test_script_guard.cpp combat/script_guard.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_script_guard PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_script_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_script_guard PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_script_guard DISCOVERY_MODE PRE_TEST)
    # #600: the equipment station's grid hooks (runtime/combat/station_cells.h), on a fake station script.
    add_executable(test_station_cells tests/test_station_cells.cpp combat/station_cells.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)
    set_source_files_properties(tests/test_station_cells.cpp combat/station_cells.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_station_cells PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_station_cells PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_station_cells PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_station_cells DISCOVERY_MODE PRE_TEST)

    # #600: the DOT FIELD script's sound and scene-set hooks (runtime/combat/dot_script.h), on a fake DOT script.
    add_executable(test_dot_script tests/test_dot_script.cpp combat/dot_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_dot_script.cpp combat/dot_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_dot_script PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_dot_script PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_dot_script PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_dot_script DISCOVERY_MODE PRE_TEST)

    # #2242 (H-DOTT): the DOT FIELD remote trigger script's dispatch and next-node hooks (runtime/combat/dot_trigger.h),
    # on a fake copy of the detonator script.
    add_executable(test_dot_trigger tests/test_dot_trigger.cpp combat/dot_trigger.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_dot_trigger.cpp combat/dot_trigger.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_dot_trigger PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_dot_trigger PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_dot_trigger PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_dot_trigger DISCOVERY_MODE PRE_TEST)

    # PLAN-v7 H-CTRL (#2242): the gear controller's chain decisions and the equip cell's chain words, on a fake cell (pure).
    add_executable(test_gear_controller tests/test_gear_controller.cpp combat/gear_controller.cpp)
    set_source_files_properties(tests/test_gear_controller.cpp combat/gear_controller.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_gear_controller PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_gear_controller PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
    gtest_discover_tests(test_gear_controller DISCOVERY_MODE PRE_TEST)

    # #2242 (H-BARR): the barrier copies' value sites through the script hook table (runtime/combat/barrier_copies.h),
    # on a fake copy image holding the stock bytes at each site.
    add_executable(test_barrier_copies tests/test_barrier_copies.cpp combat/barrier_copies.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_barrier_copies.cpp combat/barrier_copies.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_barrier_copies PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_barrier_copies PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_barrier_copies PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_barrier_copies DISCOVERY_MODE PRE_TEST)

    # #2242 (H-LOC): the translocator's effect (runtime/combat/loc_script.h): the token, the counter and the guard, on a fake
    # detonator image that holds the pinned bytes. Links the drone's guard and spawn (drone_script.cpp), which it calls.
    add_executable(test_loc_script tests/test_loc_script.cpp combat/loc_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_loc_script.cpp combat/loc_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_loc_script PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_loc_script PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_loc_script PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_loc_script DISCOVERY_MODE PRE_TEST)

    # #2242 (H-WALL-a): the UMBRAL VEIL wall's decision, renew rule and checked global-length patch (runtime/combat/wall_script.h),
    # on buffers and a fake script image. Pure apart from the Log() call on a refused patch (nevr_core).
    add_executable(test_wall_script tests/test_wall_script.cpp combat/wall_script.cpp)
    set_source_files_properties(tests/test_wall_script.cpp combat/wall_script.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_wall_script PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_wall_script PRIVATE GTest::gtest GTest::gtest_main nevr_core)
    gtest_discover_tests(test_wall_script DISCOVERY_MODE PRE_TEST)

    # #2242 (H-POD-a): the podium terminal's rules page 2 (runtime/combat/podium_pages.h): the page logic, and the six rows
    # installed through the script hook table on a fake terminal image (MinHook, the prologue check, Rule 6 on a refusal).
    add_executable(test_podium_pages tests/test_podium_pages.cpp combat/podium_pages.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_podium_pages.cpp combat/podium_pages.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_podium_pages PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_podium_pages PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_podium_pages PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_podium_pages DISCOVERY_MODE PRE_TEST)

    # #600: the shared magazine's frisbee condition (runtime/combat/shared_magazine.h), on a fake shared magazine script.
    add_executable(test_shared_magazine tests/test_shared_magazine.cpp combat/shared_magazine.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)
    set_source_files_properties(tests/test_shared_magazine.cpp combat/shared_magazine.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_shared_magazine PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_shared_magazine PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_shared_magazine PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_shared_magazine DISCOVERY_MODE PRE_TEST)

    # #600: the spawn orbs' PAUSE hook and slot (runtime/combat/orb_pause.h), on a fake spawn point script.
    add_executable(test_orb_pause tests/test_orb_pause.cpp combat/orb_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_orb_pause.cpp combat/orb_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_orb_pause PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_orb_pause PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_orb_pause PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_orb_pause DISCOVERY_MODE PRE_TEST)

    # #600: Combat's clocks and PAUSE (runtime/combat/clock_pause.h), 15 hooks on a fake game-mode script.
    add_executable(test_clock_pause tests/test_clock_pause.cpp combat/clock_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_clock_pause.cpp combat/clock_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_clock_pause PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_clock_pause PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_clock_pause PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_clock_pause DISCOVERY_MODE PRE_TEST)

    # #2242: the announcer callouts (runtime/combat/announcer_callouts.h), on a fake announcer script.
    add_executable(test_announcer_callouts tests/test_announcer_callouts.cpp combat/announcer_callouts.cpp hook/script_hooks.cpp hook/hook_guard.cpp "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp")
    set_source_files_properties(tests/test_announcer_callouts.cpp combat/announcer_callouts.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_announcer_callouts PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_announcer_callouts PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_announcer_callouts PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_announcer_callouts DISCOVERY_MODE PRE_TEST)

    # #600: POINT RATE and PAUSE on the capture points (runtime/combat/point_rate.h), on a fake capture point script.
    add_executable(test_point_rate tests/test_point_rate.cpp combat/point_rate.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_point_rate.cpp combat/point_rate.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_point_rate PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_point_rate PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_point_rate PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_point_rate DISCOVERY_MODE PRE_TEST)

    # #2242: the drone's death explosion from the stock drone script (runtime/combat/drone_script.h): the dispatcher's
    # record, the stubs' node layout (run on the detonator's pinned constructors) and the pins.
    add_executable(test_drone_script tests/test_drone_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_drone_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_drone_script PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_drone_script PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_drone_script PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_drone_script DISCOVERY_MODE PRE_TEST)

    # #600: the RULES page's starting scores on the capture points (runtime/combat/capture_scores.h), on two fake scripts.
    add_executable(test_capture_scores tests/test_capture_scores.cpp combat/capture_scores.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_capture_scores.cpp combat/capture_scores.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_capture_scores PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_capture_scores PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_capture_scores PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_capture_scores DISCOVERY_MODE PRE_TEST)

    # #600: the RULES page's time rows in Combat (runtime/combat/capture_time.h), on a fake game-mode script.
    add_executable(test_capture_time tests/test_capture_time.cpp combat/capture_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_capture_time.cpp combat/capture_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_capture_time PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_capture_time PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_capture_time PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_capture_time DISCOVERY_MODE PRE_TEST)

    # #600: the capture point's unlock time and its countdown under PAUSE (runtime/combat/unlock_time.h).
    add_executable(test_unlock_time tests/test_unlock_time.cpp combat/unlock_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_unlock_time.cpp combat/unlock_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_unlock_time PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_unlock_time PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_unlock_time PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_unlock_time DISCOVERY_MODE PRE_TEST)

    # #600: TEAM READY's hooks and slot on Combat's game-mode script (runtime/combat/team_ready.h), on a fake script.
    add_executable(test_team_ready tests/test_team_ready.cpp combat/team_ready.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_team_ready.cpp combat/team_ready.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_team_ready PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_team_ready PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_team_ready PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_team_ready DISCOVERY_MODE PRE_TEST)

    # #600: the podium terminal's RULES button in Combat (runtime/combat/rules_button.h), on a fake podium script.
    add_executable(test_rules_button tests/test_rules_button.cpp combat/rules_button.cpp hook/script_hooks.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_rules_button.cpp combat/rules_button.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_rules_button PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_rules_button PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_rules_button PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_rules_button DISCOVERY_MODE PRE_TEST)

    # #600: the per-script hook table and the CScriptResource load/free wraps, against fake script images under MinHook.
    # The production tables are linked in too: R1's test registers every one of them together (ADR 0039).
    set(NEVR_SCRIPT_TABLE_SOURCES combat/announcer_callouts.cpp combat/capture_scores.cpp combat/capture_time.cpp
      combat/clock_pause.cpp combat/dot_script.cpp combat/drone_script.cpp combat/orb_pause.cpp combat/podium_pages.cpp
      combat/point_rate.cpp combat/rules_button.cpp combat/script_guard.cpp combat/shared_magazine.cpp combat/station_cells.cpp
      combat/team_ready.cpp combat/unlock_time.cpp "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp")
    add_executable(test_script_hooks tests/test_script_hooks.cpp hook/script_hooks.cpp hook/script_resource_hook.cpp
      hook/hook_guard.cpp ${NEVR_SCRIPT_TABLE_SOURCES})
    set_source_files_properties(tests/test_script_hooks.cpp hook/script_hooks.cpp hook/script_resource_hook.cpp
      hook/hook_guard.cpp ${NEVR_SCRIPT_TABLE_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_script_hooks PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_script_hooks PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_script_hooks PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_script_hooks DISCOVERY_MODE PRE_TEST)

    # #1139: the two observer hooks and Poll under MinHook, against a fake image with the real prologues at their RVAs.
    add_executable(test_render_config_hook tests/test_render_config_hook.cpp patch/render_config.cpp
      patch/render_config_hook.cpp patch/gpu_score.cpp hook/hook_guard.cpp log/runtime_adapter_note.cpp)
    set_source_files_properties(tests/test_render_config_hook.cpp patch/render_config.cpp
      patch/render_config_hook.cpp patch/gpu_score.cpp hook/hook_guard.cpp log/runtime_adapter_note.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_render_config_hook PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS
      NEVR_RENDER_CONFIG_TESTING)
    target_include_directories(test_render_config_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_render_config_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_render_config_hook DISCOVERY_MODE PRE_TEST)

    add_executable(test_callback_unregistration
      tests/test_callback_unregistration.cpp
      tests/test_main_thread_handoff.cpp
      server/callback_unregistration.cpp
      server/main_thread_handoff.cpp
      server/server_context.cpp)
    set_source_files_properties(tests/test_callback_unregistration.cpp tests/test_main_thread_handoff.cpp
      server/callback_unregistration.cpp server/main_thread_handoff.cpp server/server_context.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_callback_unregistration PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_callback_unregistration PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_callback_unregistration DISCOVERY_MODE PRE_TEST)

    # The UPnP mapping a registration waits for, run off the game thread (server/upnp_announce.h).
    add_executable(test_upnp_announce
      tests/test_upnp_announce.cpp
      server/upnp_announce.cpp)
    set_source_files_properties(tests/test_upnp_announce.cpp server/upnp_announce.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_upnp_announce PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_upnp_announce PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_upnp_announce DISCOVERY_MODE PRE_TEST)

    # The ServerDB token a registration waits for, minted off the game thread (server/serverdb_token_wait.h).
    add_executable(test_serverdb_token_wait
      tests/test_serverdb_token_wait.cpp
      server/serverdb_token_wait.cpp)
    set_source_files_properties(tests/test_serverdb_token_wait.cpp server/serverdb_token_wait.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_serverdb_token_wait PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_serverdb_token_wait PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_serverdb_token_wait DISCOVERY_MODE PRE_TEST)

    # Issue #38: entrant accessors read the lobby's live entrant array.
    add_executable(test_server_context
      tests/test_server_context.cpp
      server/server_context.cpp)
    set_source_files_properties(tests/test_server_context.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_context PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_context PRIVATE GTest::gtest GTest::gtest_main nevr_core ws2_32)
    gtest_discover_tests(test_server_context DISCOVERY_MODE PRE_TEST)

    # #2374: test_registration_answer.cpp (the refusal and close-before-answer lines) rides in this executable.
    add_executable(test_session_unregister
      tests/test_session_unregister.cpp
      tests/test_registration_answer.cpp
      server/session_unregister.cpp
      server/server_context.cpp
      server/protobuf_transport.cpp
      server/websocket_client.cpp
      server/websocket_frame.cpp
      log/url_diagnostics.cpp)
    set_source_files_properties(tests/test_session_unregister.cpp tests/test_registration_answer.cpp server/session_unregister.cpp server/server_context.cpp
      server/protobuf_transport.cpp log/url_diagnostics.cpp server/websocket_client.cpp server/websocket_frame.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_session_unregister PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_session_unregister PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_session_unregister PRIVATE
      GTest::gtest GTest::gtest_main nevr_api ixwebsocket::ixwebsocket CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_session_unregister nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_session_unregister PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_session_unregister DISCOVERY_MODE PRE_TEST)

    # co-op AI diagnostic (issue #63): the pure decisions behind patch/coop_ai_trace.cpp.
    add_executable(test_coop_ai_trace tests/test_coop_ai_trace.cpp)
    target_include_directories(test_coop_ai_trace PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_coop_ai_trace PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_coop_ai_trace DISCOVERY_MODE PRE_TEST)

    # #954 frame-time probe: the PURE half (frame/frame_stats.h: ring, window math, return-address predicate,
    # ovrPerfStats extraction, log lines). The hook and the log call (frame_stats.cpp) are not linked here.
    add_executable(test_frame_stats tests/test_frame_stats.cpp)
    target_include_directories(test_frame_stats PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_frame_stats PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_frame_stats DISCOVERY_MODE PRE_TEST)

    # The build's language standard: this binary fails to compile below C++23 (std::expected, the __cplusplus assert).
    add_executable(test_cxx_standard tests/test_cxx_standard.cpp)
    target_include_directories(test_cxx_standard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cxx_standard PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_cxx_standard DISCOVERY_MODE PRE_TEST)

    add_executable(test_xpid_patch tests/test_xpid_patch.cpp)
    target_include_directories(test_xpid_patch PRIVATE
      ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(test_xpid_patch PRIVATE GTest::gtest GTest::gtest_main)
    # DISCOVERY_MODE PRE_TEST: defer test discovery to ctest-invocation time instead
    # of running the cross-compiled .exe as a POST_BUILD step. The default POST_BUILD
    # discovery executes the Windows binary on the Linux build host under Wine with a
    # 5s timeout, which the Wine cold-start exceeds — failing the build even though the
    # tests themselves pass. PRE_TEST keeps `cmake --build` from launching Wine.
    gtest_discover_tests(test_xpid_patch DISCOVERY_MODE PRE_TEST)

    # HTTP session API port scan (#1511): pure logic, no socket.
    add_executable(test_http_port_scan tests/test_http_port_scan.cpp)
    target_include_directories(test_http_port_scan PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_http_port_scan PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_http_port_scan DISCOVERY_MODE PRE_TEST)

    # mic_dsp unit tests (GH#15) — the PURE ring-buffer and downmix/resample
    # logic behind the WASAPI mic provider (runtime/patch/mic_provider.cpp).
    # Compiles core/mic_dsp.cpp directly (the same TU nevr_core links): no
    # windows.h, no capture device, no Wine needed to exercise this math.
    add_executable(test_mic_dsp
      tests/test_mic_dsp.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp)
    set_source_files_properties(tests/test_mic_dsp.cpp ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_mic_dsp PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_mic_dsp PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_mic_dsp DISCOVERY_MODE PRE_TEST)

    # test_mic_owner_thread.cpp (GH #51) rides in the same executable, so the
    # existing `just test-auth-unit` loop runs it with no recipe change.
    add_executable(test_mic_lifecycle
      tests/test_mic_lifecycle.cpp
      tests/test_mic_owner_thread.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_lifecycle.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_capture_drain.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_owner_thread.cpp)
    set_source_files_properties(tests/test_mic_lifecycle.cpp tests/test_mic_owner_thread.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_lifecycle.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_capture_drain.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp
      ${CMAKE_SOURCE_DIR}/src/core/mic_owner_thread.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_mic_lifecycle PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_mic_lifecycle PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_mic_lifecycle DISCOVERY_MODE PRE_TEST)

    add_executable(test_telemetry_snapshot_store tests/test_telemetry_snapshot_store.cpp)
    set_source_files_properties(tests/test_telemetry_snapshot_store.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_telemetry_snapshot_store PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_telemetry_snapshot_store PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_telemetry_snapshot_store DISCOVERY_MODE PRE_TEST)

    # Telemetry property keys pinned to the CSymbol64 of their names, and the getters' owner and key (#915);
    # the game's state symbols to the telemetry status enum (#921).
    add_executable(test_telemetry_game_properties tests/test_telemetry_game_properties.cpp)
    set_source_files_properties(tests/test_telemetry_game_properties.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_telemetry_game_properties PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_telemetry_game_properties PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main nevr_api)
    gtest_discover_tests(test_telemetry_game_properties DISCOVERY_MODE PRE_TEST)

    # nevr_config unit tests (N133 S2) — parse a sample config.yaml in isolation:
    # nested plugin args, ${VAR:?} secrets interpolation (set and unset->fail),
    # ${VAR:-default}, and unknown-top-level-key rejection. Links the real
    # nevr_config (in nevr_core) + yaml-cpp; no consumer is wired yet.
    add_executable(test_nevr_config tests/test_nevr_config.cpp)
    # The test includes only nevr_config.h (yaml-cpp-free via pImpl), so it needs
    # no yaml headers and no windows/PCH gymnastics — but skip the PCH anyway to
    # match the other test targets and keep it independent of the runtime PCH.
    set_source_files_properties(tests/test_nevr_config.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_nevr_config PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_nevr_config PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp)
    gtest_discover_tests(test_nevr_config DISCOVERY_MODE PRE_TEST)

    # NevrConfig::Set (#2060): the first config.yaml writer, tested only through the interface. Same link as test_nevr_config.
    add_executable(test_nevr_config_set tests/test_nevr_config_set.cpp)
    set_source_files_properties(tests/test_nevr_config_set.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_nevr_config_set PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_nevr_config_set PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp)
    gtest_discover_tests(test_nevr_config_set DISCOVERY_MODE PRE_TEST)

    # service_map behaviour-equivalence tests (N133 S3) — the PURE resolution core
    # of the config.cpp cutover (flat->path map, service-host fallback, scheme
    # redirect). Compiles service_map.cpp and service_redirect.cpp directly (the
    # same TUs nevr_runtime links)
    # + nevr_core (nevr_config) + yaml-cpp. No game stubs: service_map.cpp has no
    # windows/Log/extern dependencies. The impure half (service_config.cpp) is NOT
    # linked here — it is exercised by the differential server run.
    add_executable(test_service_map
      tests/test_service_map.cpp
      tests/test_bridge_policy.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp)
    set_source_files_properties(
      tests/test_service_map.cpp
      tests/test_bridge_policy.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_service_map PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_service_map PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_service_map DISCOVERY_MODE PRE_TEST)

    # The CDN settings read from config.yaml (cdn/cdn_config.h, the one reader the PC and the Quest share): header-only over
    # nevr_config, so it links nevr_core and yaml-cpp only.
    add_executable(test_cdn_config tests/test_cdn_config.cpp)
    set_source_files_properties(tests/test_cdn_config.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_cdn_config PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cdn_config PRIVATE GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp)
    gtest_discover_tests(test_cdn_config DISCOVERY_MODE PRE_TEST)

    # The plugin SDK's YAML subset parser (sdk/include/nevr/yaml_config.h): header-only, so it needs only the SDK target.
    add_executable(test_yaml_config tests/test_yaml_config.cpp)
    set_source_files_properties(tests/test_yaml_config.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_yaml_config PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_yaml_config PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
    gtest_discover_tests(test_yaml_config DISCOVERY_MODE PRE_TEST)

    # The equipment station's icon-key tables (runtime/combat/station_icon_keys.h): header-only data VeilNet binary-searches.
    add_executable(test_station_icon_keys tests/test_station_icon_keys.cpp)
    set_source_files_properties(tests/test_station_icon_keys.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_station_icon_keys PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_station_icon_keys PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_station_icon_keys DISCOVERY_MODE PRE_TEST)

    # Stable C-string storage and direct config-accessor failure-boundary tests.
    add_executable(test_service_config
      tests/test_service_config.cpp
      tests/test_stable_string_pool.cpp
      tests/test_config_yaml_choice.cpp
      lifecycle/cli_reject.cpp
      lifecycle/config_yaml_source.cpp
      lifecycle/service_config.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      lifecycle/stable_string_pool.cpp
      ext/plugin_load_plan.cpp)
    target_compile_definitions(test_service_config PRIVATE NEVR_TEST_HOOKS)
    set_source_files_properties(
      tests/test_service_config.cpp
      tests/test_stable_string_pool.cpp
      tests/test_config_yaml_choice.cpp
      lifecycle/cli_reject.cpp
      lifecycle/config_yaml_source.cpp
      lifecycle/service_config.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      lifecycle/stable_string_pool.cpp
      ext/plugin_load_plan.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_service_config PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_BINARY_DIR})
    target_link_libraries(test_service_config PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nevr_abi yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_service_config DISCOVERY_MODE PRE_TEST)

    add_library(test_stable_string_pool_fixture SHARED
      tests/stable_string_pool_fixture.cpp
      lifecycle/stable_string_pool.cpp)
    target_include_directories(test_stable_string_pool_fixture PRIVATE ${CMAKE_SOURCE_DIR}/src)
    set_source_files_properties(
      tests/stable_string_pool_fixture.cpp
      lifecycle/stable_string_pool.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    set_target_properties(test_stable_string_pool_fixture PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_stable_string_pool_fixture"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")

    add_library(test_stable_string_pool_destructible_control SHARED
      tests/stable_string_pool_destructible_control.cpp)
    set_target_properties(test_stable_string_pool_destructible_control PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_stable_string_pool_destructible_control"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
    add_dependencies(test_service_config
      test_stable_string_pool_fixture
      test_stable_string_pool_destructible_control)

    # docs/adr/0048: the PC's nevr_maps::MapFs (cdn/windows_map_fs.cpp) on a temp folder, through WindowsEnv's held open (env_windows.cpp),
    # and the map channel's event tag. The test defines Log() to read the event lines, so it compiles the two files it needs instead of
    # linking nevr_core.
    set(_windows_map_fs_test_sources tests/windows_map_fs_test.cpp "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp")
    add_executable(test_windows_map_fs ${_windows_map_fs_test_sources})
    set_source_files_properties(${_windows_map_fs_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_windows_map_fs PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_windows_map_fs PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_windows_map_fs nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_windows_map_fs PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_windows_map_fs DISCOVERY_MODE PRE_TEST)

    # docs/adr/0048 (the recipes): the PC's stock source over a synthetic install in a temp folder, through the shared half
    # (core/stock_source.cpp), the PC file seam's stamps (cdn/windows_map_fs.cpp) and the manifest folders installed_levels finds.
    set(_stock_source_test_sources tests/stock_source_test.cpp cargo/stock_source.cpp
      "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/stock_source.cpp" server/installed_levels.cpp)
    add_executable(test_stock_source ${_stock_source_test_sources})
    set_source_files_properties(${_stock_source_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_stock_source PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_stock_source PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk zstd::libzstd
      CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_stock_source nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_stock_source PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_stock_source DISCOVERY_MODE PRE_TEST)

    # #703: the content-addressed asset cache (patch/asset_cache.cpp), driven for real against a temp directory.
    # P5: the cache's Evict deletes through the owned-removal guard (core/owned_remove.h). This target links no nevr_core, so the Win32
    # guard is compiled in as a source; it needs only windows.h and core/owned_remove_rules.h.
    add_executable(test_asset_cache
      tests/test_asset_cache.cpp
      patch/asset_cache.cpp
      "${CMAKE_SOURCE_DIR}/src/core/owned_remove_win32.cpp")
    set_source_files_properties(tests/test_asset_cache.cpp patch/asset_cache.cpp
      "${CMAKE_SOURCE_DIR}/src/core/owned_remove_win32.cpp"
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_asset_cache PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_asset_cache PRIVATE
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json advapi32)
    gtest_discover_tests(test_asset_cache DISCOVERY_MODE PRE_TEST)

    # #857: the nevr root's paths (core/nevr_root.h) and the one-time move into it (lifecycle/nevr_root_move.cpp), driven for
    # real against a temp tree.
    add_executable(test_nevr_root
      tests/test_nevr_root.cpp
      lifecycle/nevr_root_move.cpp)
    set_source_files_properties(tests/test_nevr_root.cpp lifecycle/nevr_root_move.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_nevr_root PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_nevr_root PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_nevr_root PRIVATE GTest::gtest GTest::gtest_main nevr_core)
    gtest_discover_tests(test_nevr_root DISCOVERY_MODE PRE_TEST)

    # EVR codec (compat/evr_codec.cpp): platform-neutral frame parse/build and login layout, the same
    # source the Quest target compiles. login_profile.cpp supplies the real profile JSON the tests parse.
    # test_lobby_frame.cpp (#929, header-only compat/lobby_frame.h on top of the codec) rides in this executable.
    add_executable(test_evr_codec
      tests/test_evr_codec.cpp
      tests/test_lobby_frame.cpp
      compat/evr_codec.cpp
      compat/login_profile.cpp)
    set_source_files_properties(tests/test_evr_codec.cpp tests/test_lobby_frame.cpp compat/evr_codec.cpp
      compat/login_profile.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_evr_codec PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_evr_codec PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_evr_codec DISCOVERY_MODE PRE_TEST)

    # Session router (compat/session_router.cpp, #708 S0): the source the Quest target compiles, with its host
    # test (plain main, no framework: the Quest NDK build shares the file), run under Wine here.
    add_executable(test_session_router
      ../quest/tests/session_router_test.cpp
      compat/session_router.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(../quest/tests/session_router_test.cpp compat/session_router.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_session_router PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_session_router PRIVATE nevr::plugin_sdk nlohmann_json::nlohmann_json)

    # Self-check unit (compat/self_check.cpp): the registry that reports a run-card check's result as one
    # remote log string, and the SNSRemoteLogSetv3 frame builder it sends through. Platform neutral, the same
    # sources the Quest target compiles.
    add_executable(test_self_check
      tests/test_self_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_self_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_self_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_self_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_self_check DISCOVERY_MODE PRE_TEST)

    # Crash report send (core/crash_send.h, #1689): the reports a crash left in the crash folder go to nevr-api once,
    # from the BugSplat64.dll host and the Quest sentinel. Header only; the reports it reads come from the real writer
    # (core/crash_report.cpp), so the test links it.
    add_executable(test_crash_send
      tests/test_crash_send.cpp
      ${CMAKE_SOURCE_DIR}/src/core/crash_report.cpp)
    set_source_files_properties(tests/test_crash_send.cpp ${CMAKE_SOURCE_DIR}/src/core/crash_report.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_crash_send PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_compile_options(test_crash_send PRIVATE -Werror)
    target_link_libraries(test_crash_send PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_crash_send DISCOVERY_MODE PRE_TEST)

    # Player log upload (core/log_send.h, #1788, ADR 0030): the tail of the session logs goes to nevr-api when the player taps
    # "Send log", and the service answers with a short code. Header only; the files are real files in a scratch folder and the
    # answers come from a fake POST.
    add_executable(test_log_send tests/test_log_send.cpp)
    set_source_files_properties(tests/test_log_send.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_log_send PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_compile_options(test_log_send PRIVATE -Werror)
    target_link_libraries(test_log_send PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_log_send DISCOVERY_MODE PRE_TEST)

    # The host's POST (host/crash_send_winhttp.cpp): WinHTTP loaded by name, against a loopback server. nevr_host_core
    # holds the production unit, built with the host's own flags.
    add_executable(test_host_crash_send tests/test_host_crash_send.cpp)
    set_source_files_properties(tests/test_host_crash_send.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_host_crash_send PRIVATE -Werror)
    target_link_libraries(test_host_crash_send PRIVATE nevr_host_core GTest::gtest GTest::gtest_main ws2_32)
    gtest_discover_tests(test_host_crash_send DISCOVERY_MODE PRE_TEST)

    # The host's own crash report (host/crash_report_host.cpp, #1689): a crash the runtime does not report leaves a report
    # the sender reads. The unit is the one BugSplat64.dll carries (nevr_host_core).
    add_executable(test_host_crash_report tests/test_host_crash_report.cpp)
    set_source_files_properties(tests/test_host_crash_report.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_host_crash_report PRIVATE -Werror)
    target_link_libraries(test_host_crash_report PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_host_crash_report DISCOVERY_MODE PRE_TEST)

    # The #398 self-check (compat/party_share_check.h): each service answer to a party data share is one
    # self-check result. Header only on top of the self-check unit and the party symbol table.
    add_executable(test_party_share_check
      tests/test_party_share_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_party_share_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_party_share_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_party_share_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_party_share_check DISCOVERY_MODE PRE_TEST)

    # The #403 self-check (compat/party_leave_check.h): each SNSPartyLeaveNotify the game client receives is one
    # self-check result. Header only on top of the self-check unit and the party symbol table.
    add_executable(test_party_leave_check
      tests/test_party_leave_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_party_leave_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_party_leave_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_party_leave_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_party_leave_check DISCOVERY_MODE PRE_TEST)

    # The #392 self-check (lifecycle/quit_check.h): the client's game loop returning is one
    # self-check result. Header only on top of the self-check unit .
    add_executable(test_quit_check
      tests/test_quit_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_quit_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_quit_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_quit_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_quit_check DISCOVERY_MODE PRE_TEST)

    # The #405 self-check (compat/friend_request_check.h): each friend request that arrives, repeats or ends is one
    # self-check result. Header only on top of the self-check unit and the party symbol table.
    add_executable(test_friend_request_check
      tests/test_friend_request_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_friend_request_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_friend_request_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_friend_request_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_friend_request_check DISCOVERY_MODE PRE_TEST)

    # The #562 self-check (compat/credential_cache_check.h): what the credential cache did in this process is one
    # self-check result. Header only on top of the self-check unit and the party symbol table.
    add_executable(test_credential_cache_check
      tests/test_credential_cache_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_credential_cache_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_credential_cache_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_credential_cache_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_credential_cache_check DISCOVERY_MODE PRE_TEST)

    # #520: which game socket is config, login or matchmaker (compat/socket_role.h): header only, pure.
    add_executable(test_socket_role tests/test_socket_role.cpp)
    set_source_files_properties(tests/test_socket_role.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_socket_role PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_socket_role PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_socket_role DISCOVERY_MODE PRE_TEST)

    # #1254: what a refused login does (compat/login_refusal.h): header only, pure.
    add_executable(test_login_refusal tests/test_login_refusal.cpp)
    set_source_files_properties(tests/test_login_refusal.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_login_refusal PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_login_refusal PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_login_refusal DISCOVERY_MODE PRE_TEST)

    # ADR 0048 decision 9: the session pin's login entries as the PC login carries them, and the pure RegistrationEntries
    # (the registration does not carry them yet: KNOWN-WRONG #2796). The pure part is core/map_session_pin.cpp, in nevr_core;
    # the byte-identical login check reads the real login_profile.cpp.
    add_executable(test_map_session_pin tests/test_map_session_pin.cpp compat/login_profile.cpp)
    set_source_files_properties(tests/test_map_session_pin.cpp compat/login_profile.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_map_session_pin PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_map_session_pin PRIVATE nevr_core GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_map_session_pin DISCOVERY_MODE PRE_TEST)

    # #1845: the log level of a relative \\?\ path the CreateDirectoryW hook creates (platform-compat's nt_path_log.h): header only, pure.
    add_executable(test_nt_path_log tests/nt_path_log_test.cpp)
    set_source_files_properties(tests/nt_path_log_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_nt_path_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_nt_path_log PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_nt_path_log DISCOVERY_MODE PRE_TEST)

    # #575: which paths the game folder redirect moves to the nEVR root (platform-compat's game_folder_redirect_rules.h):
    # header only, pure.
    add_executable(test_game_folder_redirect_rules tests/game_folder_redirect_rules_test.cpp)
    set_source_files_properties(tests/game_folder_redirect_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_game_folder_redirect_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_game_folder_redirect_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_game_folder_redirect_rules DISCOVERY_MODE PRE_TEST)

    # #575: the game folder redirect's hooks, installed for real (MinHook on kernelbase.dll's file calls) in the test
    # process, with an install and an nEVR root of the test's own under the run root.
    add_executable(test_game_folder_redirect tests/test_game_folder_redirect.cpp
                   ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_game_folder_redirect.cpp
                                ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp
                                PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_game_folder_redirect PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_game_folder_redirect PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_game_folder_redirect PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_game_folder_redirect DISCOVERY_MODE PRE_TEST)

    # platform_compat's CreateDirectory hooks (the Wine _temp fix and the game folder redirect's folder creation), installed for real
    # (MinHook on kernelbase.dll) in the test process, with the nEVR root of the test's own under the run root.
    add_executable(test_platform_compat_createdir tests/test_platform_compat_createdir.cpp
                   ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/platform_compat.cpp
                   ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp)
    # platform_compat.cpp includes <windows.h> first and relies on the module's precompiled header (src/core/pch.h), as the module does.
    set_source_files_properties(tests/test_platform_compat_createdir.cpp
                                ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp
                                PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_precompile_headers(test_platform_compat_createdir PRIVATE "${CMAKE_SOURCE_DIR}/src/core/pch.h")
    target_compile_definitions(test_platform_compat_createdir PRIVATE NEVR_USE_MINHOOK NEVR_MODULE_EXPORTS)
    target_include_directories(test_platform_compat_createdir PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_platform_compat_createdir PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core secur32 ole32)
    gtest_discover_tests(test_platform_compat_createdir DISCOVERY_MODE PRE_TEST)

    # #906, docs/adr/0017: the client half of the invite codes (patch/invite_wizard.h): header only, pure.
    # It links the generated symbol cache: the map cards' level names are the cache's, and the test reads them from it.
    add_executable(test_invite_wizard tests/test_invite_wizard.cpp log/symcache_data.cpp)
    set_source_files_properties(tests/test_invite_wizard.cpp log/symcache_data.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_wizard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_wizard PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_invite_wizard DISCOVERY_MODE PRE_TEST)

    # #1156, docs/adr/0017: the request worker (patch/invite_worker.h): header only, pure, a real thread over a fake transport.
    add_executable(test_invite_worker tests/test_invite_worker.cpp)
    set_source_files_properties(tests/test_invite_worker.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_worker PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_worker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_invite_worker DISCOVERY_MODE PRE_TEST)

    # #1278, docs/adr/0017: what the service's answer becomes in the wizard's text (patch/invite_answer_text.h): header only, pure.
    add_executable(test_invite_answer_text tests/test_invite_answer_text.cpp)
    set_source_files_properties(tests/test_invite_answer_text.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_answer_text PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_answer_text PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_invite_answer_text DISCOVERY_MODE PRE_TEST)

    # #1401, docs/adr/0017 ("Join"): the join of a resolved code (patch/invite_join.h): header only, pure, a fake game seam.
    add_executable(test_invite_join tests/test_invite_join.cpp)
    set_source_files_properties(tests/test_invite_join.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_join PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_join PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_invite_join DISCOVERY_MODE PRE_TEST)

    # #1156, docs/adr/0017: the invite transport (patch/invite_transport.h, patch/invite_transport_curl.cpp): libcurl against a
    # scripted loopback server.
    add_executable(test_invite_transport tests/test_invite_transport.cpp patch/invite_transport_curl.cpp)
    set_source_files_properties(tests/test_invite_transport.cpp patch/invite_transport_curl.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_transport PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_transport PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl ws2_32)
    gtest_discover_tests(test_invite_transport DISCOVERY_MODE PRE_TEST)

    # #1156, docs/adr/0017: the invite service (patch/invite_service.cpp): config key, address check, transport and worker.
    add_executable(test_invite_service tests/test_invite_service.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp)
    set_source_files_properties(tests/test_invite_service.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_service PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_service PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json CURL::libcurl ws2_32)
    gtest_discover_tests(test_invite_service DISCOVERY_MODE PRE_TEST)

    # The CDN's PC edge (src/cdn/env_windows.cpp) on a temp directory: files, SHA-256, device facts and the clock. No network.
    add_executable(test_env_windows tests/test_env_windows.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp")
    set_source_files_properties(tests/test_env_windows.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_env_windows PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_env_windows PRIVATE GTest::gtest GTest::gtest_main nevr_core CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_env_windows nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_env_windows PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_env_windows DISCOVERY_MODE PRE_TEST)

    # #1415, docs/adr/0017: the per-frame applier (patch/invite_answer_apply.cpp) against the real invite service; the writer,
    # the join and the log are stubs (tests/invite_apply_stubs.cpp).
    add_executable(test_invite_answer_apply tests/test_invite_answer_apply.cpp tests/invite_apply_stubs.cpp patch/invite_answer_apply.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp)
    set_source_files_properties(tests/test_invite_answer_apply.cpp tests/invite_apply_stubs.cpp patch/invite_answer_apply.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_answer_apply PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_answer_apply PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json CURL::libcurl ws2_32)
    gtest_discover_tests(test_invite_answer_apply DISCOVERY_MODE PRE_TEST)

    # #906, docs/adr/0017: what the wizard's cards chose (patch/invite_choices.h): header only, pure.
    add_executable(test_invite_choices tests/test_invite_choices.cpp)
    set_source_files_properties(tests/test_invite_choices.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_invite_choices PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_invite_choices PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_invite_choices DISCOVERY_MODE PRE_TEST)

    # #896, #906, docs/adr/0017: the UI text writer (patch/ui_text.h): header only, pure.
    add_executable(test_ui_text tests/test_ui_text.cpp)
    set_source_files_properties(tests/test_ui_text.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_ui_text PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_ui_text PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_ui_text DISCOVERY_MODE PRE_TEST)

    # #963: the CREATE GAME guild picker (patch/guild_picker.h): header only, pure.
    add_executable(test_guild_picker tests/test_guild_picker.cpp)
    set_source_files_properties(tests/test_guild_picker.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_guild_picker PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_guild_picker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_guild_picker DISCOVERY_MODE PRE_TEST)

    # The #408 self-check (compat/status_redirect_check.h): the game's API connections counted as redirected or
    # passed through. Header only on top of the self-check unit.
    add_executable(test_status_redirect_check
      tests/test_status_redirect_check.cpp
      compat/self_check.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_status_redirect_check.cpp compat/self_check.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_status_redirect_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_status_redirect_check PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_status_redirect_check DISCOVERY_MODE PRE_TEST)

    # Legacy <-> current translator (compat/legacy_codec.cpp): platform neutral like evr_codec, so it builds
    # and runs on its own. It is not part of BugSplat64.dll until the legacy mode wires it in.
    find_package(ZLIB REQUIRED)
    add_executable(test_legacy_codec
      tests/test_legacy_codec.cpp
      compat/legacy_codec.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_legacy_codec.cpp compat/legacy_codec.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_legacy_codec PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_legacy_codec PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json zstd::libzstd ZLIB::ZLIB)
    gtest_discover_tests(test_legacy_codec DISCOVERY_MODE PRE_TEST)

    # CSymbol64Hash with plain `char` unsigned, as under the NDK's AArch64 clang (#657). A change to
    # nevr/symbol_hash.h that zero-extends a byte >= 0x80 passes with the default signed char and fails here.
    add_executable(test_symbol_hash tests/test_symbol_hash.cpp)
    set_source_files_properties(tests/test_symbol_hash.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_symbol_hash PRIVATE -funsigned-char)
    target_include_directories(test_symbol_hash PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_symbol_hash PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_symbol_hash DISCOVERY_MODE PRE_TEST)

    # The PC half of the published plugin SDK (sdk/include/nevr/pc/: safe_memory.h, hook_manager.h, nevr_common.h), on pages and
    # files the test makes, under real MinHook. No game image.
    add_executable(test_sdk_pc_headers tests/test_sdk_pc_headers.cpp)
    set_source_files_properties(tests/test_sdk_pc_headers.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_sdk_pc_headers PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_sdk_pc_headers PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main minhook)
    gtest_discover_tests(test_sdk_pc_headers DISCOVERY_MODE PRE_TEST)

    # The game-log symbol resolver (log/symcache.cpp) against a table the test defines in place of the generated
    # log/symcache_data.cpp.
    add_executable(test_symcache tests/test_symcache.cpp log/symcache.cpp)
    set_source_files_properties(tests/test_symcache.cpp log/symcache.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_symcache PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_symcache PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_symcache DISCOVERY_MODE PRE_TEST)

    # The envelopes GameServerLib sends for a session lock, unlock, accept and removal (server/session_envelopes.h), the
    # GUID text they carry (server/guid_text.h) and the slot a broadcaster message names (server/slot_index.h). Header-only.
    add_executable(test_server_session_envelopes tests/test_server_session_envelopes.cpp)
    set_source_files_properties(tests/test_server_session_envelopes.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_session_envelopes PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_session_envelopes PRIVATE GTest::gtest GTest::gtest_main nevr_api)
    gtest_discover_tests(test_server_session_envelopes DISCOVERY_MODE PRE_TEST)

    # P27 (#1774): the -noovr argument-lookup waiver decision (patch/cmdline_waiver.h; no Windows call).
    add_executable(test_cmdline_waiver tests/test_cmdline_waiver.cpp)
    set_source_files_properties(tests/test_cmdline_waiver.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_cmdline_waiver PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cmdline_waiver PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_cmdline_waiver DISCOVERY_MODE PRE_TEST)

    # The per-login legacy session (compat/legacy_session.cpp) on top of the translator; same platform-neutral
    # rules, so it also builds and runs on its own.
    add_executable(test_legacy_session
      tests/test_legacy_session.cpp
      compat/legacy_session.cpp
      compat/legacy_codec.cpp
      compat/evr_codec.cpp)
    set_source_files_properties(tests/test_legacy_session.cpp compat/legacy_session.cpp compat/legacy_codec.cpp
      compat/evr_codec.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_legacy_session PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_legacy_session PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json zstd::libzstd ZLIB::ZLIB)
    gtest_discover_tests(test_legacy_session DISCOVERY_MODE PRE_TEST)

    # #2161: plugin resource sets: the format (nevr/resource_set.h), the registry and its mount checks
    # (core/resource_set_registry.cpp), the shadow it builds (core/resource_shadow.cpp) and the PE image mapping
    # (patch/image_file_range.h), and a map's file set's shared rules with the portable SHA-256 its re-hash uses
    # (quest/data/sha256.cpp; docs/adr/0048 decision 5). std, zstd and the SDK only.
    add_executable(test_resource_sets
      tests/test_resource_sets.cpp
      "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp")
    set_source_files_properties(tests/test_resource_sets.cpp "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp" "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp"
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_resource_sets PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_resource_sets PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main zstd::libzstd)
    gtest_discover_tests(test_resource_sets DISCOVERY_MODE PRE_TEST)

    # The plugin asset registry (patch/asset_registry.cpp): std + nlohmann-json only, so it builds and runs on
    # its own. The hooks that serve it to the engine (patch/plugin_assets.cpp) are in BugSplat64.dll.
    add_executable(test_asset_registry
      tests/test_asset_registry.cpp
      patch/asset_registry.cpp)
    set_source_files_properties(tests/test_asset_registry.cpp patch/asset_registry.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_asset_registry PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_asset_registry PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_asset_registry DISCOVERY_MODE PRE_TEST)

    add_executable(test_social_facade
      tests/test_social_facade.cpp
      patch/social_facade_object.cpp
      compat/social_names.cpp)
    target_compile_definitions(test_social_facade PRIVATE NEVR_TEST_HOOKS NEVR_USE_MINHOOK)
    set_source_files_properties(tests/test_social_facade.cpp patch/social_facade_object.cpp compat/social_names.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_social_facade PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_social_facade PRIVATE
      GTest::gtest GTest::gtest_main nevr_core minhook zstd::libzstd nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_social_facade DISCOVERY_MODE PRE_TEST)

    # test_server_timestep.cpp (#511, header-only lifecycle/server_timestep.h) rides in this executable.
    add_executable(test_early_quit_lockout tests/test_early_quit_lockout.cpp tests/test_server_timestep.cpp)
    set_source_files_properties(tests/test_early_quit_lockout.cpp tests/test_server_timestep.cpp
                                PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_early_quit_lockout PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_early_quit_lockout PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_early_quit_lockout DISCOVERY_MODE PRE_TEST)

    # #1774 (P46): the SNSEarlyQuitFeatureFlags callback, replaced whole under MinHook against a fake game image.
    add_executable(test_early_quit_feature_flags tests/test_early_quit_feature_flags.cpp patch/early_quit_lockout.cpp
      hook/hook_guard.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_early_quit_feature_flags.cpp patch/early_quit_lockout.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_early_quit_feature_flags PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_early_quit_feature_flags PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_early_quit_feature_flags PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_early_quit_feature_flags DISCOVERY_MODE PRE_TEST)

    # test_lobby_full_backoff.cpp (#1011, header-only patch/lobby_full_backoff_rules.h): the lobby-full retry policy.
    add_executable(test_lobby_full_backoff tests/test_lobby_full_backoff.cpp)
    target_include_directories(test_lobby_full_backoff PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_lobby_full_backoff PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_lobby_full_backoff DISCOVERY_MODE PRE_TEST)

    # test_queued_join_log.cpp (#2163): the [NEVR.MATCH] rules, and the four hooks under MinHook against a fake game image.
    add_executable(test_queued_join_log tests/test_queued_join_log.cpp patch/queued_join_log.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_queued_join_log.cpp patch/queued_join_log.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_queued_join_log PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_queued_join_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_queued_join_log PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_queued_join_log DISCOVERY_MODE PRE_TEST)

    # test_server_features.cpp (#2333, header-only compat/server_features.h): the statement a server makes and a client reads.
    add_executable(test_server_features tests/test_server_features.cpp)
    set_source_files_properties(tests/test_server_features.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_server_features PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_server_features PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_server_features DISCOVERY_MODE PRE_TEST)

    # peer_message_rules_test.cpp (#2365, header-only compat/peer_message_rules.h): the codec of nEVR's control messages on
    # the game's broadcaster and each rule that refuses one.
    add_executable(test_peer_message_rules tests/peer_message_rules_test.cpp)
    set_source_files_properties(tests/peer_message_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_peer_message_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_peer_message_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api
      nevr::plugin_sdk)
    gtest_discover_tests(test_peer_message_rules DISCOVERY_MODE PRE_TEST)

    # peer_dispatch_rules_test.cpp (brief 10 G1a, header-only compat/peer_dispatch_rules.h and the typed envelope codec of
    # compat/peer_message_rules.h): the handler table for plugin messages on the game's broadcaster, and the bound of a typed body.
    add_executable(test_peer_dispatch_rules tests/peer_dispatch_rules_test.cpp)
    set_source_files_properties(tests/peer_dispatch_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_peer_dispatch_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_peer_dispatch_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api
      nevr::plugin_sdk)
    gtest_discover_tests(test_peer_dispatch_rules DISCOVERY_MODE PRE_TEST)

    # telemetry_events_test.cpp: the events a telemetry frame finds by comparing two snapshots (server/telemetry_events.h) and the game
    # status symbols' mapping (server/telemetry_game_status.h).
    add_executable(test_telemetry_events tests/telemetry_events_test.cpp)
    set_source_files_properties(tests/telemetry_events_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_telemetry_events PRIVATE -Werror)
    target_include_directories(test_telemetry_events PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_telemetry_events PRIVATE GTest::gtest GTest::gtest_main nevr_api)
    gtest_discover_tests(test_telemetry_events DISCOVERY_MODE PRE_TEST)

    # cdn_start_rules_test.cpp (PLAN-v7 G9; header-only lifecycle/cdn_start_rules.h): the self-update trial the PC client's CDN start
    # decides over pending.json, and which sets a server publishes. Compiles the engine's start unit and the names it reads.
    add_executable(test_cdn_start_rules tests/cdn_start_rules_test.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp)
    set_source_files_properties(tests/cdn_start_rules_test.cpp ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_cdn_start_rules PRIVATE -Werror)
    target_include_directories(test_cdn_start_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cdn_start_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_cdn_start_rules DISCOVERY_MODE PRE_TEST)

    # peer_message_test.cpp (#2365): the PC half (compat/peer_message.cpp) against a fake game context, a fake broadcaster and a
    # fake GetAuthorityPeer: when it listens, who it greets and answers, what it refuses and logs.
    add_executable(test_peer_message tests/peer_message_test.cpp compat/peer_message.cpp)
    set_source_files_properties(tests/peer_message_test.cpp compat/peer_message.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_peer_message PRIVATE -Werror)
    target_include_directories(test_peer_message PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_peer_message PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api nevr_core
      nevr::plugin_sdk)
    gtest_discover_tests(test_peer_message DISCOVERY_MODE PRE_TEST)

    # plugin_broadcast_test.cpp (plugin API v10, ext/plugin_broadcast.cpp): the host's three broadcast calls a plugin's context
    # points at, against the handler table and the typed-message half (compat/peer_message.cpp): the status each answer maps to,
    # a handler reached by a delivered message, one handler per type, a plugin's handlers removed at its end, the records.
    add_executable(test_plugin_broadcast tests/plugin_broadcast_test.cpp ext/plugin_broadcast.cpp compat/peer_message.cpp)
    set_source_files_properties(tests/plugin_broadcast_test.cpp ext/plugin_broadcast.cpp compat/peer_message.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_plugin_broadcast PRIVATE -Werror)
    target_include_directories(test_plugin_broadcast PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_plugin_broadcast PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api nevr_core
      nevr::plugin_sdk)
    gtest_discover_tests(test_plugin_broadcast DISCOVERY_MODE PRE_TEST)

    # combat_edge_test.cpp (combat/combat_edge.cpp, S58): the one PC edge of the combat core's port per process: the create-once guard,
    # the role and flags, the owner's context and its ticks, the started record, and what Shutdown drops. Links the real
    # combat_host_windows.cpp (nevr_combat); the broadcast calls and Log() are defined by the test.
    add_executable(test_combat_edge tests/combat_edge_test.cpp combat/combat_edge.cpp)
    set_source_files_properties(tests/combat_edge_test.cpp combat/combat_edge.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_combat_edge PRIVATE -Werror)
    target_include_directories(test_combat_edge PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_edge PRIVATE GTest::gtest GTest::gtest_main nevr_combat nlohmann_json::nlohmann_json nevr_api
      nevr::plugin_sdk)
    gtest_discover_tests(test_combat_edge DISCOVERY_MODE PRE_TEST)

    # test_lobby_settings_hook.cpp (#2333): the LobbySettingsCB hook under MinHook against a fake game image.
    add_executable(test_lobby_settings_hook tests/test_lobby_settings_hook.cpp patch/lobby_settings_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_lobby_settings_hook.cpp patch/lobby_settings_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_lobby_settings_hook PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_lobby_settings_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_lobby_settings_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core
      nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_lobby_settings_hook DISCOVERY_MODE PRE_TEST)

    # test_deadlock_monitor.cpp: the monitor thread loop (patch/deadlock_monitor_loop.h), the one the hook runs.
    add_executable(test_deadlock_monitor tests/test_deadlock_monitor.cpp)
    target_include_directories(test_deadlock_monitor PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_deadlock_monitor PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_deadlock_monitor DISCOVERY_MODE PRE_TEST)

    # test_party_follow_dedup.cpp (#1413): the lobby join state (compat/lobby_join_state.h) and the follow decision
    # (patch/party_follow_dedup_rules.h). Both header-only, pure.
    add_executable(test_party_follow_dedup tests/test_party_follow_dedup.cpp)
    target_include_directories(test_party_follow_dedup PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_party_follow_dedup PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_party_follow_dedup DISCOVERY_MODE PRE_TEST)

    # test_follow_record.cpp (#1413): the party-follow proceed run and the follow-decision tracker that the JoinPartyLobby
    # and CanFollowParty hooks write from (patch/follow_record_rules.h). Header-only, pure.
    add_executable(test_follow_record tests/test_follow_record.cpp)
    target_include_directories(test_follow_record PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_follow_record PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_follow_record DISCOVERY_MODE PRE_TEST)

    # test_lobby_failure_message.cpp (#1443, header-only patch/lobby_failure_message_rules.h): the service message on the
    # error page for the lobby failure codes the game shows as a literal.
    add_executable(test_lobby_failure_message tests/test_lobby_failure_message.cpp)
    target_include_directories(test_lobby_failure_message PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_lobby_failure_message PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_lobby_failure_message DISCOVERY_MODE PRE_TEST)

    # test_menu_version_label.cpp (#747, header-only patch/menu_version_label_rules.h).
    add_executable(test_menu_version_label tests/test_menu_version_label.cpp)
    set_source_files_properties(tests/test_menu_version_label.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_menu_version_label PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_menu_version_label PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_menu_version_label DISCOVERY_MODE PRE_TEST)

    # test_equipment_refire.cpp (#2121, header-only patch/equipment_refire_rules.h; the Quest host test compiles the same header).
    add_executable(test_equipment_refire tests/test_equipment_refire.cpp)
    set_source_files_properties(tests/test_equipment_refire.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_equipment_refire PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_equipment_refire PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_equipment_refire DISCOVERY_MODE PRE_TEST)

    # new_unlocks_clear_rules_test.cpp (#2410, header-only patch/new_unlocks_clear_rules.h).
    add_executable(test_new_unlocks_clear tests/new_unlocks_clear_rules_test.cpp)
    set_source_files_properties(tests/new_unlocks_clear_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_new_unlocks_clear PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_new_unlocks_clear PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_new_unlocks_clear DISCOVERY_MODE PRE_TEST)

    # test_dronemuzzle_rules.cpp (#2337, header-only patch/dronemuzzle_rules.h; the Quest host test compiles the same header).
    add_executable(test_dronemuzzle_rules tests/test_dronemuzzle_rules.cpp)
    set_source_files_properties(tests/test_dronemuzzle_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_dronemuzzle_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_dronemuzzle_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_dronemuzzle_rules DISCOVERY_MODE PRE_TEST)

    # test_powerboost_rules.cpp (#2339, header-only patch/powerboost_rules.h; the Quest host test compiles the same header).
    add_executable(test_powerboost_rules tests/test_powerboost_rules.cpp)
    set_source_files_properties(tests/test_powerboost_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_powerboost_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_powerboost_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_powerboost_rules DISCOVERY_MODE PRE_TEST)

    # test_ec_rules.cpp (#2358, header-only patch/ec_rules.h; the Quest host test compiles the same header).
    add_executable(test_ec_rules tests/test_ec_rules.cpp)
    set_source_files_properties(tests/test_ec_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_ec_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_ec_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_ec_rules DISCOVERY_MODE PRE_TEST)

    # test_dronekill_rules.cpp (#2359, header-only patch/dronekill_rules.h; the Quest host test compiles the same header).
    add_executable(test_dronekill_rules tests/test_dronekill_rules.cpp)
    set_source_files_properties(tests/test_dronekill_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_dronekill_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_dronekill_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_dronekill_rules DISCOVERY_MODE PRE_TEST)

    # test_ecfx_rules.cpp (#2349, header-only patch/ecfx_rules.h; the Quest host test compiles the same header).
    add_executable(test_ecfx_rules tests/test_ecfx_rules.cpp)
    set_source_files_properties(tests/test_ecfx_rules.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_ecfx_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_ecfx_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_ecfx_rules DISCOVERY_MODE PRE_TEST)

    # test_splash_skip.cpp (#962, header-only patch/splash_skip_rules.h).
    add_executable(test_splash_skip tests/test_splash_skip.cpp)
    set_source_files_properties(tests/test_splash_skip.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_splash_skip PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_splash_skip PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_splash_skip DISCOVERY_MODE PRE_TEST)

    # test_ui_texture_mips.cpp (#961, header-only patch/ui_texture_mips_rules.h).
    add_executable(test_ui_texture_mips tests/test_ui_texture_mips.cpp)
    set_source_files_properties(tests/test_ui_texture_mips.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_ui_texture_mips PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_ui_texture_mips PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_ui_texture_mips DISCOVERY_MODE PRE_TEST)

    # test_cmdline_strip.cpp (#515, header-only lifecycle/cmdline_strip.h); nevr_core supplies g_headlessTickRateHz.
    add_executable(test_cmdline_strip tests/test_cmdline_strip.cpp tests/test_timestep_log.cpp)
    set_source_files_properties(tests/test_cmdline_strip.cpp tests/test_timestep_log.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_cmdline_strip PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cmdline_strip PRIVATE GTest::gtest GTest::gtest_main nevr_core)
    gtest_discover_tests(test_cmdline_strip DISCOVERY_MODE PRE_TEST)

    # test_cli_check.cpp (#1253, header-only lifecycle/cli_check.h over core/cli_flags.h and core/cli_option_value.h).
    add_executable(test_cli_check tests/test_cli_check.cpp)
    set_source_files_properties(tests/test_cli_check.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_cli_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cli_check PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_cli_check DISCOVERY_MODE PRE_TEST)

    # The custom-map probes' game-free half (probe/probe_logic.cpp): the config reader, the level diff, the P-SUBLEVEL matcher,
    # the P-SKEW client and the P-RULES store check. Nothing is hooked.
    add_executable(test_map_probe tests/test_map_probe.cpp probe/probe_logic.cpp)
    set_source_files_properties(tests/test_map_probe.cpp probe/probe_logic.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_map_probe PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_map_probe PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk)
    gtest_discover_tests(test_map_probe DISCOVERY_MODE PRE_TEST)

    # test_scenario_ui_text.cpp (#906, the ui_text fire action in runtime/scenario/scenario_protocol.h) and test_scenario_invite.cpp
    # (#1156, the invite fire actions) ride in this executable.
    add_executable(test_scenario_early_quit tests/test_scenario_early_quit.cpp tests/test_scenario_ui_text.cpp tests/test_scenario_invite.cpp)
    set_source_files_properties(tests/test_scenario_early_quit.cpp tests/test_scenario_ui_text.cpp tests/test_scenario_invite.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_scenario_early_quit PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_scenario_early_quit PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_scenario_early_quit DISCOVERY_MODE PRE_TEST)

    # test_return_to_lobby_hold.cpp (#58, header-only lifecycle/return_to_lobby_hold.h) and
    # test_server_bringup.cpp (#45, #592, header-only lifecycle/server_bringup.h) and
    # test_return_to_lobby_queue.cpp (#730, header-only lifecycle/return_to_lobby_queue.h) and
    # test_window_watch.cpp (#341, the decision half of frame/window_watch.h) ride in this executable.
    add_executable(test_schannel_cred_guard tests/test_schannel_cred_guard.cpp tests/test_return_to_lobby_hold.cpp
                   tests/test_server_bringup.cpp tests/test_return_to_lobby_queue.cpp tests/test_window_watch.cpp)
    target_include_directories(test_schannel_cred_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_schannel_cred_guard PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
    gtest_discover_tests(test_schannel_cred_guard DISCOVERY_MODE PRE_TEST)

    add_executable(test_hooking tests/test_hooking.cpp)
    target_compile_definitions(test_hooking PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_hooking PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_hooking PRIVATE GTest::gtest GTest::gtest_main minhook)
    gtest_discover_tests(test_hooking DISCOVERY_MODE PRE_TEST)

    # #1774: the loading-tip node hooks, installed into a hand-assembled image under real MinHook (no game binary).
    add_executable(test_loading_tips tests/test_loading_tips.cpp patch/loading_tips.cpp hook/hook_guard.cpp
      hook/hook_liveness.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_loading_tips.cpp patch/loading_tips.cpp hook/hook_guard.cpp
      hook/hook_liveness.cpp log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_loading_tips PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_loading_tips PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_loading_tips PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_loading_tips DISCOVERY_MODE PRE_TEST)

    # DllLoadHook load-filter test (#361): the real LoadLibrary hooks under MinHook.
    add_executable(test_dll_load_hook tests/test_dll_load_hook.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_dll_load_hook.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_dll_load_hook PRIVATE NEVR_USE_MINHOOK NEVR_DLL_LOAD_HOOK_TESTING NEVR_TEST_HOOKS)
    target_include_directories(test_dll_load_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_dll_load_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    # #504's timing fixture loads the stand-in pnsrad.dll that test_export_trace builds.
    add_dependencies(test_dll_load_hook nevr_export_trace_fixture)
    gtest_discover_tests(test_dll_load_hook DISCOVERY_MODE PRE_TEST)

    # The combat module's write gate (runtime/combat/write_gate.h): a write that overlaps a range the runtime hooked
    # (HookGuard) or wrote (ProcessMemcpy) is refused. Links the real guard and the real Log().
    add_executable(test_combat_write_gate tests/test_combat_write_gate.cpp combat/write_gate.cpp hook/hook_guard.cpp)
    set_source_files_properties(tests/test_combat_write_gate.cpp combat/write_gate.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_combat_write_gate PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_combat_write_gate PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_write_gate PRIVATE GTest::gtest GTest::gtest_main nevr_core)
    gtest_discover_tests(test_combat_write_gate DISCOVERY_MODE PRE_TEST)

    # #2336: the bullet spawn's one detour (runtime/combat/bullet_spawn_hook.h) under MinHook against a fake game image: both
    # filters run in order for one call, a drop stops the rest, and a second detour on the spawn is still refused by the gate.
    add_executable(test_combat_bullet_spawn tests/test_combat_bullet_spawn.cpp combat/bullet_spawn_hook.cpp combat/write_gate.cpp
      hook/hook_guard.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_combat_bullet_spawn.cpp combat/bullet_spawn_hook.cpp combat/write_gate.cpp
      hook/hook_guard.cpp log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_combat_bullet_spawn PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_combat_bullet_spawn PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_bullet_spawn PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_combat_bullet_spawn DISCOVERY_MODE PRE_TEST)

    # S56b: the input filter list (patch/input_filter_rules.h), pure, with a fake input state and fake filters.
    add_executable(test_input_filter tests/test_input_filter.cpp)
    set_source_files_properties(tests/test_input_filter.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_input_filter PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_input_filter PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_input_filter DISCOVERY_MODE PRE_TEST)

    # S56b: the one detour on echovr.exe's ovr_GetInputState wrapper (patch/input_filter_hook.h) under MinHook, against a fake
    # game image holding the wrapper's real 55 bytes at their real RVA, and the slot it jumps through.
    add_executable(test_input_filter_hook tests/test_input_filter_hook.cpp patch/input_filter_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_input_filter_hook.cpp patch/input_filter_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_input_filter_hook PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_input_filter_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_input_filter_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
    gtest_discover_tests(test_input_filter_hook DISCOVERY_MODE PRE_TEST)

    # The Detours and __try shims of the EchoCombat ports (runtime/combat/cat_compat.cpp): the transaction, the fault handler and
    # the settings reads, against the real HookGuard, write gate and MinHook, on hand-assembled targets.
    add_executable(test_combat_cat_compat tests/test_combat_cat_compat.cpp combat/cat_compat.cpp combat/write_gate.cpp
      hook/hook_guard.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_combat_cat_compat.cpp combat/cat_compat.cpp combat/write_gate.cpp
      hook/hook_guard.cpp log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_combat_cat_compat PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
    target_include_directories(test_combat_cat_compat PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_cat_compat PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core
      nlohmann_json::nlohmann_json nevr::plugin_sdk)
    gtest_discover_tests(test_combat_cat_compat DISCOVERY_MODE PRE_TEST)

    # FillRegistrationMetadata (server/registration_metadata.cpp) over an install this test lays out, with config.yaml, the combat
    # module's features and the plugin level registrations stood in for.
    add_executable(test_registration_metadata tests/test_registration_metadata.cpp server/registration_metadata.cpp
      server/installed_levels.cpp)
    set_source_files_properties(tests/test_registration_metadata.cpp server/registration_metadata.cpp
      server/installed_levels.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_registration_metadata PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_registration_metadata PRIVATE GTest::gtest GTest::gtest_main nevr_core zstd::libzstd
      nlohmann_json::nlohmann_json nevr_api nevr::plugin_sdk)
    gtest_discover_tests(test_registration_metadata DISCOVERY_MODE PRE_TEST)

    # The combat module's group defaults and the balance transform's merge (runtime/combat): pure headers.
    add_executable(test_combat_settings tests/test_combat_settings.cpp)
    set_source_files_properties(tests/test_combat_settings.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_combat_settings PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_settings PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_combat_settings DISCOVERY_MODE PRE_TEST)

    # #2289: the combat module's match type, from the stored session game type (runtime/combat/match_type.h). Links the real store.
    add_executable(test_combat_match_type tests/test_combat_match_type.cpp lifecycle/arena_round_time.cpp)
    set_source_files_properties(tests/test_combat_match_type.cpp lifecycle/arena_round_time.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_combat_match_type PRIVATE NEVR_ARENA_ROUND_TIME_TESTING)
    target_include_directories(test_combat_match_type PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_match_type PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr::plugin_sdk)
    gtest_discover_tests(test_combat_match_type DISCOVERY_MODE PRE_TEST)

    # #2242 (EchoCombat 2.0.3): the RULES defaults a new session starts with, and the once-per-new-session watch (runtime/combat/rules_state.h).
    add_executable(test_veilnet_rules tests/test_veilnet_rules.cpp)
    target_include_directories(test_veilnet_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_veilnet_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_veilnet_rules DISCOVERY_MODE PRE_TEST)

    # #2242 (EchoCombat 2.0.6): the destination recency, the send gate and the hello tries (runtime/combat/veilnet_gate.h).
    add_executable(test_veilnet_gate tests/test_veilnet_gate.cpp)
    target_include_directories(test_veilnet_gate PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_veilnet_gate PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_veilnet_gate DISCOVERY_MODE PRE_TEST)

    # #2242 (EchoCombat 82ad7ba): PAYLOAD SPEED, the payload PAUSE rule and the third row's text (runtime/combat/payload_speed_rules.h).
    add_executable(test_payload_speed_rules tests/test_payload_speed_rules.cpp)
    target_include_directories(test_payload_speed_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_payload_speed_rules PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_payload_speed_rules DISCOVERY_MODE PRE_TEST)

    # #600: the PowerBoost values his release ships, for a key config.yaml leaves out (runtime/combat/shipped_settings.h).
    add_executable(test_combat_shipped_settings tests/test_combat_shipped_settings.cpp)
    set_source_files_properties(tests/test_combat_shipped_settings.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_combat_shipped_settings PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_combat_shipped_settings PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_combat_shipped_settings DISCOVERY_MODE PRE_TEST)

    # #1424: the content pack the runtime serves (runtime/content): content.json's rules, the decision over a pack the test
    # builds in a temporary folder, the paths it serves and the files it holds. Links the real decision, the real rewriter's
    # loader-lock probe and the real Log().
    add_executable(test_content_pack tests/test_content_pack.cpp content/content_json.cpp content/content_pack.cpp
      host/file_digest.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_content_pack.cpp content/content_json.cpp content/content_pack.cpp host/file_digest.cpp
      hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_content_pack PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_content_pack PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_content_pack PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_content_pack DISCOVERY_MODE PRE_TEST)

    # ADR 0048 decision 6: the map script provider and its install half over synthetic DLL images the test builds in a temporary
    # folder, beside a real content pack and the real load rewriters. The resource-set script waiver is the test's own recorder.
    # Links the real Log(). No game file is read.
    set(_map_scripts_test_sources tests/test_map_scripts.cpp content/script_provider.cpp content/map_scripts_install.cpp
      content/content_json.cpp content/content_pack.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp
      content/cdn_scripts_install.cpp log/boot_log_tee.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp")
    add_executable(test_map_scripts ${_map_scripts_test_sources})
    set_source_files_properties(${_map_scripts_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_map_scripts PRIVATE NEVR_USE_MINHOOK)
    target_include_directories(test_map_scripts PRIVATE ${CMAKE_SOURCE_DIR}/src)
    # A rekey's copy is written through the PC Env's atomic write (cdn/env_windows.cpp), which needs libcurl, ws2_32 and BCrypt.
    target_link_libraries(test_map_scripts PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core nlohmann_json::nlohmann_json
      CURL::libcurl ws2_32)
    if(MINGW)
      add_dependencies(test_map_scripts nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_map_scripts PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()
    gtest_discover_tests(test_map_scripts DISCOVERY_MODE PRE_TEST)

    # PLAN-v7 5.5 R11: the PC edge of the cargo pin (content/cargo_pin.cpp) over the CDN core it drives (cdn_run.cpp and the objects it
    # links, as the host data group does) and the shared fake Env (quest/tests/cdn_fake_env.h). No PC Env, no Win32, no hook.
    set(_cargo_pin_edge_cdn
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_limits.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_validate.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_manifest.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_plan.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_script_gate.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_store.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_run.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_prefetch.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_boot_fetch.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_demand.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_resolver.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/device_memory.cpp" "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp")
    set(_cargo_pin_edge_sources tests/test_cargo_pin_edge.cpp content/cargo_pin.cpp ${_cargo_pin_edge_cdn})
    add_executable(test_cargo_pin_edge ${_cargo_pin_edge_sources})
    set_source_files_properties(${_cargo_pin_edge_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_cargo_pin_edge PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_cargo_pin_edge PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk zstd::libzstd
      nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_cargo_pin_edge DISCOVERY_MODE PRE_TEST)

    # #593: Log() routes by boot phase. Links the real Log() (nevr_core) and the real boot tee.
    add_executable(test_boot_log_routing tests/test_boot_log_routing.cpp log/boot_log_tee.cpp)
    set_source_files_properties(tests/test_boot_log_routing.cpp log/boot_log_tee.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_boot_log_routing PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_boot_log_routing PRIVATE GTest::gtest GTest::gtest_main nevr_core)
    gtest_discover_tests(test_boot_log_routing DISCOVERY_MODE PRE_TEST)

    # plugin_load_plan tests (N134 S6) — the PURE core of the config-driven plugin
    # loader: BuildLoadPlan (ordered selection with enabled flag, file defaulting,
    # required/target carry), ArgsToJson (the v4 args_json contract), and
    # ChoosePluginInit (v4-preferred/v3-fallback). Compiles plugin_load_plan.cpp
    # directly (the same TU nevr_runtime links) + nevr_core (nevr_config) + yaml-cpp
    # + nlohmann-json. No game stubs: the builder has no windows/Log/extern deps.
    # The LoadLibrary-entangled loader (plugin_loader.cpp) is NOT linked here — it
    # is exercised by the differential server run.
    add_executable(test_plugin_load_plan
      tests/test_plugin_load_plan.cpp
      ext/plugin_load_plan.cpp
      ext/plugin_manifest.cpp)
    set_source_files_properties(tests/test_plugin_load_plan.cpp ext/plugin_load_plan.cpp
      ext/plugin_manifest.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_plugin_load_plan PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_plugin_load_plan PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_plugin_load_plan DISCOVERY_MODE PRE_TEST)

    # plugin_signature tests (ADR 0010, #741) — the pure verifier over signed fixtures that
    # tools/gen_plugin_signature_fixtures.py writes into $NEVR_SIGFIX_DIR. Links only the
    # verifier TU and crypt32/advapi32: no game stubs, no Log. The verifier comes from nevr_host_core, the one
    # library built with NEVR_HOST_TESTING, because the throwing seam exists only there (verify_host_seams.py).
    add_executable(test_plugin_signature
      tests/test_plugin_signature.cpp)
    set_source_files_properties(tests/test_plugin_signature.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_plugin_signature PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_plugin_signature PRIVATE
      nevr_host_core GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json crypt32 advapi32)
    gtest_discover_tests(test_plugin_signature DISCOVERY_MODE PRE_TEST)

    # The unsigned DLLs those fixtures are made from (ADR 0041): the `sigfix_dlls` target builds them, and
    # gen_plugin_signature_fixtures.py is handed <bin>/sigfix.
    add_subdirectory(tests/sigfix)

    # plugin_tree tests (ADR 0010, #741): a plugin's imports, delay loads and forwarders from its own directory
    # pass the same check, over fixture directories the same generator writes.
    add_executable(test_plugin_tree
      tests/test_plugin_tree.cpp
      ext/plugin_tree.cpp
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp)
    set_source_files_properties(tests/test_plugin_tree.cpp ext/plugin_tree.cpp ext/plugin_signature.cpp ext/plugin_pins.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_plugin_tree PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_plugin_tree PRIVATE
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json crypt32 advapi32)
    gtest_discover_tests(test_plugin_tree DISCOVERY_MODE PRE_TEST)

    # The runtime's half of PC self-update (ADR 0024, sections 3 and 6; #1200): the decisions, the check, the confirmation and
    # the worker's threads, against a fake core in a temp nevr root. Compiles no game stub, no Log and no core (Rust).
    add_executable(test_update_worker
      tests/test_update_worker.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/policy.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_check.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/worker.cpp
      lifecycle/update_fs_win32.cpp
      lifecycle/update_run.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp)
    set_source_files_properties(tests/test_update_worker.cpp ${CMAKE_SOURCE_DIR}/src/core/update/policy.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_check.cpp ${CMAKE_SOURCE_DIR}/src/core/update/worker.cpp
      lifecycle/update_fs_win32.cpp lifecycle/update_run.cpp ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_update_worker PRIVATE -Werror)
    target_include_directories(test_update_worker PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_update_worker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_update_worker DISCOVERY_MODE PRE_TEST)

    # The PC UpdateFs (core/update/fs.h) on its own, against a temp folder: every operation the engine asks of it.
    add_executable(test_update_fs_win32
      tests/test_update_fs_win32.cpp
      lifecycle/update_fs_win32.cpp)
    set_source_files_properties(tests/test_update_fs_win32.cpp lifecycle/update_fs_win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(test_update_fs_win32 PRIVATE -Werror)
    target_include_directories(test_update_fs_win32 PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_update_fs_win32 PRIVATE GTest::gtest GTest::gtest_main)
    gtest_discover_tests(test_update_fs_win32 DISCOVERY_MODE PRE_TEST)

    # The start's decision over pending.json (ADR 0024, section 6, R2) as the engine states it: the cases of F10 to F12 and
    # the start beside a running one, over a fake UpdateFs and no Windows header, so it builds and runs on the Linux host too.
    add_executable(engine_pending_test
      tests/engine_pending_test.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp)
    set_source_files_properties(tests/engine_pending_test.cpp ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(engine_pending_test PRIVATE -Werror)
    target_include_directories(engine_pending_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(engine_pending_test PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(engine_pending_test DISCOVERY_MODE PRE_TEST)

    # The Rust core linked into a MinGW C++ binary and called from a worker thread (ADR 0024, "What is not known"): the same staticlib and
    # system libraries nevr-runtime.dll links.
    if(NEVR_UPDATE_CORE_ENABLED)
      add_executable(test_update_core_link tests/test_update_core_link.cpp)
      set_source_files_properties(tests/test_update_core_link.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
      target_include_directories(test_update_core_link PRIVATE ${CMAKE_SOURCE_DIR})
      target_link_libraries(test_update_core_link PRIVATE GTest::gtest GTest::gtest_main nevr_install)
      gtest_discover_tests(test_update_core_link DISCOVERY_MODE PRE_TEST)
    endif()

    # plugin_trust tests (ADR 0010, #741): the pinned root matches its digest, the policy is well formed.
    add_executable(test_plugin_trust
      tests/test_plugin_trust.cpp
      ext/plugin_trust.cpp
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp)
    set_source_files_properties(tests/test_plugin_trust.cpp ext/plugin_trust.cpp ext/plugin_signature.cpp ext/plugin_pins.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_plugin_trust PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_plugin_trust PRIVATE GTest::gtest GTest::gtest_main crypt32 advapi32)
    gtest_discover_tests(test_plugin_trust DISCOVERY_MODE PRE_TEST)

    # self_provenance tests (#842, ADR 0010 section 1): the label for a signed release, an unsigned build and a dev version,
    # and the module's own file read through the verifier. Compiles the decision and the verifier only, no game.
    add_executable(test_self_provenance
      tests/test_self_provenance.cpp
      ext/self_provenance.cpp
      ext/plugin_signature.cpp)
    set_source_files_properties(tests/test_self_provenance.cpp ext/self_provenance.cpp ext/plugin_signature.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_self_provenance PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_self_provenance PRIVATE GTest::gtest GTest::gtest_main crypt32 advapi32)
    gtest_discover_tests(test_self_provenance DISCOVERY_MODE PRE_TEST)

    # Behavioral tests — N68 (plugin/module tick dispatch) + N61 (callback
    # lifecycle). Links plugin_loader.cpp, module_loader.cpp, and ws_bridge.cpp
    # compiled with NEVR_TEST_HOOKS to enable mock-callback injection into the
    # static registries. The test file provides stubs for game globals (Log,
    # FatalError, EchoVR function pointers).
    #
    # ws_bridge.cpp is linked for N61: the test drives the REAL Close handler
    # through test hooks, using real ix::WebSocket objects (never connected).
    # This is the N68 pattern applied to ws_bridge — the production code IS
    # the code under test.
    add_executable(test_behavioral
      tests/test_behavioral.cpp
      ../core/owned_remove_win32.cpp
      tests/test_resource_override.cpp
      # the provider-name redirect's detour (CNSProvider::LoadByName), driven through MinHook on a stand-in.
      tests/test_provider_name_redirect.cpp
      patch/provider_name_redirect.cpp
      # #703: resource_override registers the cache's overrides through the production cache.
      patch/asset_cache.cpp
      patch/resource_override.cpp
      # #1420: the netgun bullet transforms, driven through the resource seam.
      patch/netgun_bullets.cpp
      # #1479: the five-name bullet id transform's Install counts the registrations the seam took.
      patch/netgun_bullet_ids.cpp
      # #479: the XPID patch's failure path (g_bootHookFailed, never ServerFatal) is driven for real.
      patch/xpid_patch.cpp
      # ws_bridge.cpp calls nevr_system_info::Get(). Linked as a source rather than
      # via nevr_core, because this test deliberately does NOT link core — it
      # provides its own stubs for Log/FatalError and linking the real ones
      # would collide. system_info.cpp depends on nothing but Win32, so it
      # drops in cleanly and the test drives the REAL measurement code.
      "${CMAKE_SOURCE_DIR}/src/core/system_info.cpp"
      # N112: build_identity.cpp depends on nothing but preprocessor stringify
      # macros — no Win32, no PCH, no external deps. Drops in cleanly alongside
      # system_info.cpp so the test drives the REAL compile-time constants.
      "${CMAKE_SOURCE_DIR}/src/core/build_identity.cpp"
      ext/plugin_loader.cpp
      # Plugin API v10: the loader's two calls into ext/plugin_broadcast.cpp, recorded by a stand-in (the real file reaches protobuf).
      tests/plugin_broadcast_stub.cpp
      # S58: plugin_loader.cpp's UnloadPlugins calls the combat edge's Shutdown (runtime/combat/combat_edge.h).
      combat/combat_edge.cpp
      # #60: plugin_loader.cpp builds the login's plugin report through this.
      ext/plugin_manifest.cpp
      # #432: plugin_loader.cpp and ws_bridge.cpp read the process-wide plugin asset registry.
      patch/asset_registry.cpp
      # The engine hooks that serve the registry: the N84 test installs one through InstallHookForTest (PatchDetour).
      patch/plugin_assets.cpp
      # ADR 0045: plugin_assets.cpp's read hook asks the shared CDN resolver.
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_resolver.cpp"
      # ws_bridge.cpp reads the host's file digest and version (nevr_identity.host_version).
      host/file_digest.cpp
      # #2161: the resource sets plugin_loader.cpp opens to a plugin's init and plugin_assets.cpp asks the resolver about.
      patch/resource_sets.cpp
      "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
      # ADR 0048 decision 9: ws_bridge.cpp and login_profile.cpp put the session map pin's entries into the login.
      "${CMAKE_SOURCE_DIR}/src/core/map_session_pin.cpp"
      # The pin's client join hold bounds its wait with the ADR 0048 decision 17 timeout rule.
      "${CMAKE_SOURCE_DIR}/src/core/map_server_hold.cpp"
      # docs/adr/0048 decision 5: a downloaded map's set registered from a held file, beside a plugin's set; the registry's re-hash
      # is the portable SHA-256.
      tests/resource_sets_test.cpp
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp"
      # #2161: a mounted set's levels reach installed_levels through the production key list and merge.
      server/registered_levels.cpp
      server/installed_levels.cpp
      # #741: the signature gate StageOne consults, linked as production source.
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp
      ext/plugin_tree.cpp
      ext/plugin_trust.cpp
      ext/module_loader.cpp
      log/url_diagnostics.cpp
      # patching.h's PatchDetour reports through BootLogTee while boot is running (#92).
      log/boot_log_tee.cpp
      compat/ws_bridge.cpp
      compat/session_router.cpp
      compat/ws_session_transport.cpp
      compat/login_profile.cpp
      compat/evr_codec.cpp
      # self-checks: ws_bridge.cpp wires the sender and the login gate through the unit.
      compat/self_check.cpp
      # #41: ws_bridge.cpp builds its URL credentials through the ServerDbUri encoder.
      server/serverdb_uri.cpp
      hook/symbol_corpus.cpp
      log/symcache_data.cpp
      # N84: plugin_loader calls nevr_hook_guard::VerifyAll after each plugin init.
      # Linked as production source (not a stub) so the test drives the real
      # guard — a stub here would make the N84 tests tautological.
      hook/hook_guard.cpp
      hook/hook_liveness.cpp
      # #741: plugin_loader registers its load filter with the hook.
      hook/dll_load_hook.cpp
    )
    target_compile_definitions(test_behavioral PRIVATE NEVR_TEST_HOOKS NEVR_USE_MINHOOK)
    # build_identity.cpp is compiled again here, from src/core (nevr_core's definitions are another directory's).
    nevr_build_identity_define(TARGET test_behavioral READS VERSION COMMIT_HASH COMMIT_FULL DESCRIBE BUILD_TYPE
      SOURCES "${CMAKE_SOURCE_DIR}/src/core/build_identity.cpp")
    # Disable PCH — the test has its own stub headers and must not depend on
    # the nevr_runtime precompiled header (which pulls in MinHook, etc.).
    set_source_files_properties(
      "${CMAKE_SOURCE_DIR}/src/core/system_info.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/build_identity.cpp"
      tests/test_behavioral.cpp
      tests/test_resource_override.cpp
      tests/resource_sets_test.cpp
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp"
      tests/test_provider_name_redirect.cpp
      tests/plugin_broadcast_stub.cpp
      patch/asset_cache.cpp
      patch/resource_override.cpp
      patch/netgun_bullets.cpp
      patch/netgun_bullet_ids.cpp
      patch/xpid_patch.cpp
      patch/provider_name_redirect.cpp
      ext/plugin_loader.cpp
      ext/plugin_manifest.cpp
      patch/asset_registry.cpp
      patch/plugin_assets.cpp
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp
      ext/plugin_tree.cpp
      ext/plugin_trust.cpp
      ext/module_loader.cpp
      log/url_diagnostics.cpp
      compat/ws_bridge.cpp
      compat/session_router.cpp
      compat/ws_session_transport.cpp
      compat/login_profile.cpp
      compat/evr_codec.cpp
      compat/self_check.cpp
      server/serverdb_uri.cpp
      hook/symbol_corpus.cpp
      log/symcache_data.cpp
      hook/hook_liveness.cpp
      hook/dll_load_hook.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON
    )
    target_include_directories(test_behavioral PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_BINARY_DIR}
    )
    # ws_bridge.cpp uses ixwebsocket and nlohmann-json. The test creates
    # real ix::WebSocket objects (never connected) as opaque handles.
    find_package(ixwebsocket CONFIG REQUIRED)
    find_package(nlohmann_json CONFIG REQUIRED)
    # ixwebsocket include workaround — same as the main nevr_runtime target.
    get_target_property(_ixws_includes_test ixwebsocket::ixwebsocket INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_dir ${_ixws_includes_test})
      get_filename_component(_parent_dir "${_dir}" DIRECTORY)
      target_include_directories(test_behavioral SYSTEM PRIVATE "${_parent_dir}")
    endforeach()
    # Use the same minimal bcrypt import lib as the main nevr_runtime target.
    # mbedTLS (ixwebsocket TLS backend) needs BCryptGenRandom.
    if(MINGW)
      add_dependencies(test_behavioral nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_behavioral PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>
      )
    endif()
    target_link_libraries(test_behavioral PRIVATE
      GTest::gtest GTest::gtest_main nevr::plugin_sdk nevr_combat zstd::libzstd
      ixwebsocket::ixwebsocket nlohmann_json::nlohmann_json minhook CURL::libcurl
      ws2_32 psapi advapi32 crypt32
    )

    # Hermetic DLL fixtures for the real LoadLibraryExA path in
    # test_behavioral's plugin-loader diagnostics. They are placed beside the
    # test executable (under bin/plugins), which is exactly where LoadPlugins
    # resolves configured DLLs when the executable is the host module.
    add_library(test_plugin_future_api SHARED
      tests/plugin_future_api_test_dll.cpp)
    target_compile_definitions(test_plugin_future_api PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_future_api PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_future_api PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_future_api"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    add_library(test_plugin_onframe SHARED
      tests/plugin_onframe_test_dll.cpp)
    target_compile_definitions(test_plugin_onframe PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_onframe PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_onframe PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_onframe"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    # #598: two builds of one fixture that logs through ctx->log, so a test can tell two plugins' ids apart.
    foreach(_logging_suffix a b)
      add_library(test_plugin_logging_${_logging_suffix} SHARED
        tests/plugin_logging_test_dll.cpp)
      target_compile_definitions(test_plugin_logging_${_logging_suffix} PRIVATE NEVR_PLUGIN_EXPORTS
        TEST_PLUGIN_NAME="test-plugin-logging-${_logging_suffix}")
      target_link_libraries(test_plugin_logging_${_logging_suffix} PRIVATE nevr::plugin_sdk)
      set_target_properties(test_plugin_logging_${_logging_suffix} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "test_plugin_logging_${_logging_suffix}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    endforeach()
    # #1094: a plugin that reads the main level from its init, per-frame and state-change contexts.
    add_library(test_plugin_level SHARED
      tests/plugin_level_test_dll.cpp)
    target_compile_definitions(test_plugin_level PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_level PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_level PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_level"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    # #2161: a plugin that carries a resource set in its own file and registers it from its init.
    add_library(test_plugin_resources SHARED
      tests/plugin_resources_test_dll.cpp)
    target_compile_definitions(test_plugin_resources PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_resources PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_resources PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_resources"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    add_library(test_plugin_init_fail SHARED
      tests/plugin_init_fail_test_dll.cpp)
    target_compile_definitions(test_plugin_init_fail PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_init_fail PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_init_fail PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_init_fail"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    add_library(test_plugin_partial_init_fail SHARED
      tests/plugin_partial_init_fail_test_dll.cpp)
    target_compile_definitions(test_plugin_partial_init_fail PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_partial_init_fail PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_partial_init_fail PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_partial_init_fail"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    add_library(test_plugin_info_keeper SHARED
      tests/plugin_info_keeper_test_dll.cpp)
    target_compile_definitions(test_plugin_info_keeper PRIVATE NEVR_PLUGIN_EXPORTS)
    target_link_libraries(test_plugin_info_keeper PRIVATE nevr::plugin_sdk)
    set_target_properties(test_plugin_info_keeper PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_info_keeper"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    # The entry-point prefix is Nevr; a plugin built before that exports Nvr. One fixture of each.
    foreach(_exports_fixture nevr deprecated)
      add_library(test_plugin_${_exports_fixture}_exports SHARED
        tests/plugin_${_exports_fixture}_exports_test_dll.cpp)
      target_compile_definitions(test_plugin_${_exports_fixture}_exports PRIVATE NEVR_PLUGIN_EXPORTS)
      target_link_libraries(test_plugin_${_exports_fixture}_exports PRIVATE nevr::plugin_sdk)
      set_target_properties(test_plugin_${_exports_fixture}_exports PROPERTIES
        PREFIX ""
        OUTPUT_NAME "test_plugin_${_exports_fixture}_exports"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    endforeach()
    add_dependencies(test_behavioral test_plugin_future_api test_plugin_onframe test_plugin_init_fail
      test_plugin_partial_init_fail test_plugin_info_keeper test_plugin_logging_a test_plugin_logging_b
      test_plugin_level test_plugin_resources
      test_plugin_nevr_exports test_plugin_deprecated_exports)

    # The guard the test uses to remove its own copies (RemoveCopies), on the Win32 implementation.
    set_source_files_properties(../core/owned_remove_win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    gtest_discover_tests(test_behavioral DISCOVERY_MODE PRE_TEST)

    # CachedAuthToken claim parsing is header-only production code. Keep it in
    # a small independent executable so JWT regressions do not require the
    # network-facing token-auth module or a live Nakama service.
    add_executable(test_token_auth
      tests/test_token_auth.cpp)
    set_source_files_properties(tests/test_token_auth.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(test_token_auth PRIVATE NEVR_TEST_HOOKS)
    target_include_directories(test_token_auth PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_SOURCE_DIR}/src/modules/token-auth/src)
    target_link_libraries(test_token_auth PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json nevr_token_auth_test_hooks)
    gtest_discover_tests(test_token_auth DISCOVERY_MODE PRE_TEST)

    # test_lobby_settings_relay.cpp (#905, server/lobby_settings_relay.cpp) rides in this executable so the existing
    # `just test-auth-unit` loop runs it with no recipe change.
    add_executable(test_messages tests/test_messages.cpp tests/test_lobby_settings_relay.cpp server/messages.cpp
      server/session_success_dispatch.cpp server/lobby_settings_relay.cpp)
    set_source_files_properties(tests/test_messages.cpp tests/test_lobby_settings_relay.cpp server/messages.cpp
      server/session_success_dispatch.cpp server/lobby_settings_relay.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_messages PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_messages PRIVATE
      GTest::gtest GTest::gtest_main nevr_abi nevr_api nlohmann_json::nlohmann_json ZLIB::ZLIB ws2_32)
    gtest_discover_tests(test_messages DISCOVERY_MODE PRE_TEST)

    # test_plugin_logger.cpp (#34, header-only sdk/include/nevr/plugin_logger.h) and
    # test_plugin_log.cpp (#598, header-only ext/plugin_log.h) and
    # test_rate_limiter.cpp (#894, header-only log/rate_limiter.h) ride in this
    # executable so the existing `just test-auth-unit` loop runs it.
    add_executable(test_crash_recovery
      tests/test_crash_recovery.cpp tests/test_game_line_format.cpp tests/test_bridge_line.cpp tests/test_broadcaster_pointer_guard.cpp tests/test_process_memory.cpp tests/test_pnsrad_diag_queue.cpp tests/test_pnsrad_load_queue.cpp tests/test_json_escape.cpp tests/test_plugin_logger.cpp tests/test_level_gate.cpp tests/test_plugin_log.cpp tests/test_resource_registry.cpp tests/test_bounded_thread.cpp tests/test_reader_gate.cpp tests/test_checked_patch.cpp tests/test_credits_text.cpp tests/test_menu_page.cpp tests/test_netgun_bullets.cpp tests/test_netgun_bullet_ids.cpp tests/test_rate_limiter.cpp tests/log_filter_config_test.cpp log/log_filter_config.cpp tests/passthrough_forward_rules_test.cpp tests/log_retention_test.cpp tests/test_run_log_record.cpp tests/test_error_dialog_depth.cpp tests/test_clock_skew.cpp lifecycle/crash_dump_format.cpp tests/test_crash_report_pe.cpp lifecycle/crash_report_pe.cpp tests/test_crash_first.cpp lifecycle/crash_first_filter.cpp tests/test_owned_remove.cpp ../core/owned_remove_win32.cpp ${NEVR_CREDITS_BLOCK_CPP})
    set_source_files_properties(tests/test_crash_recovery.cpp tests/test_game_line_format.cpp tests/test_bridge_line.cpp tests/test_broadcaster_pointer_guard.cpp tests/test_process_memory.cpp tests/test_pnsrad_diag_queue.cpp tests/test_pnsrad_load_queue.cpp tests/test_json_escape.cpp tests/test_plugin_logger.cpp tests/test_level_gate.cpp tests/test_plugin_log.cpp tests/test_resource_registry.cpp tests/test_bounded_thread.cpp tests/test_reader_gate.cpp tests/test_checked_patch.cpp tests/test_credits_text.cpp tests/test_menu_page.cpp tests/test_netgun_bullets.cpp tests/test_netgun_bullet_ids.cpp tests/test_rate_limiter.cpp tests/log_filter_config_test.cpp log/log_filter_config.cpp tests/passthrough_forward_rules_test.cpp tests/log_retention_test.cpp tests/test_run_log_record.cpp tests/test_error_dialog_depth.cpp tests/test_clock_skew.cpp lifecycle/crash_dump_format.cpp tests/test_crash_report_pe.cpp lifecycle/crash_report_pe.cpp tests/test_crash_first.cpp lifecycle/crash_first_filter.cpp tests/test_owned_remove.cpp ../core/owned_remove_win32.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(test_crash_recovery PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_crash_recovery PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
    gtest_discover_tests(test_crash_recovery DISCOVERY_MODE PRE_TEST)
  endif()
endif()
