# Which GTest binaries need MinGW and Wine: an inventory

Measured 2026-11-23 on the release line `release/v6.20.0` at `82e7e83f32182684dcf6df0ac94962b07e308d2a`. This record is
dated by design (`docs/audits/README.md`): it cites the tree as it was when measured. It classifies every GTest binary the
test map names (`gtest:<binary>` in `tools/test_map/components/*.jsonl`) by whether its code needs Windows, so the ones that
do not can be built with the host compiler and run natively (`just test-native-unit`, the `linux-native-debug` preset), and
MinGW plus Wine is kept for the ones that do.

## How it was measured

1. **The files each binary compiles.** The test map's rows were inverted: a file whose row lists `gtest:<binary>` is a file
   that binary reads (its sources, the headers they include, and the sources of the libraries it links;
   `tools/internal/testmap/removed.go`). 223 binaries.
2. **Windows markers in those files**, comments removed first: an `#include` of a Windows or Windows-only header (`windows.h`,
   `winsock2.h`, `ws2tcpip.h`, `winhttp.h`, `dbghelp.h`, `shellapi.h`, `psapi.h`, `bcrypt.h`, `MinHook.h` and the like), and the
   names of Windows calls and types (`LoadLibrary*`, `GetProcAddress`, `GetModuleHandle*`, `VirtualProtect`, `VirtualAlloc`,
   `VirtualQuery`, `MH_*`, `DllMain`, `CreateThread`, `WaitForSingleObject`, `CreateFile*`, `ReadProcessMemory`,
   `AddVectoredExceptionHandler`, `SetUnhandledExceptionFilter`, `FlushInstructionCache`, `__declspec`, `HMODULE`,
   `HINSTANCE`, `CRITICAL_SECTION`, `SRWLOCK`). A file that also holds an `#if`/`#ifdef` on `_WIN32`, `_WIN64`,
   `__MINGW*`, `_MSC_VER`, `__linux__`, `__ANDROID__` or `__unix__` was read by hand where it decided a class: in
   `sdk/include/nevr/plugin_interface.h`, `sdk/include/nevr/pc/nevr_common.h`, `src/core/pch.h`, `src/core/run_id.h` and
   `src/abi/echovr.h` every Windows include sits inside such a branch, and `src/abi/echovr.h` has a host branch that defines
   the Windows integer types.
3. **A second scan of the candidates** (classes A and B) for the Windows names a file can use without including a Windows
   header itself (`GetLastError`, `CreateDirectory*`, `GetCurrentProcessId`, `Sleep`, `DWORD`, `HANDLE`, `__fastcall` and the
   like). It found nothing a host build lacks except `__fastcall` in `src/runtime/server/telemetry_snapshot.h`, which three
   telemetry binaries read (marked below).
4. **The build, for five of them.** `just test-native-unit` built `test_combat_host`, `test_fire_bullet_local`,
   `test_get_weapon_slot`, `test_medigun_rules` and `test_process_damage_server_targets` with the host GCC 16.2.1 and the
   MinGW build's own warnings as errors, against gtest and nlohmann-json from the `tools/quest-host-deps` tree, and ran them:
   59 tests, 5 binaries, each exit 0.

## The classes

| Class | Binaries | What it means | What the host build needs |
|---|---|---|---|
| A | 93 | No Windows header and no Windows call in anything it compiles | the target configured in the host build |
| B | 10 | Windows only inside `#ifdef _WIN32` branches of headers that also build elsewhere | as A; its host branch is the one compiled |
| C | 7 | A test helper or the code under test includes a Windows header and calls Windows for files, processes or sockets (`src/runtime/tests/run_root.h`, `src/runtime/tests/loopback_http_server.h`, `src/runtime/server/guid_text.h`) | a host twin of the helper (the Quest host tests' run root is one: `NEVR_TEST_TMP`) |
| D1 | 23 | Windows only through a library it links: `src/abi/echovr_functions.*` (the game's function table, which `nevr_abi`, and so `nevr_core`, brings in), or a `*_win32` edge whose `*_posix` twin already exists (`src/core/owned_remove_win32.cpp`, `src/runtime/lifecycle/update_fs_win32.cpp`) | `nevr_core` split so a test can link its portable half, or the posix twin linked in its place; `test_update_worker`'s own source already runs on the host that way in `src/quest/host_tests/groups/shared.cmake` |
| P | 90 | The code under test, or the test itself, calls Windows: hooks and their guards (`src/core/hooking.h`, `src/runtime/hook/*`), process memory, the `BugSplat64.dll` host, crash capture and reports, minidumps, system module loading | MinGW and Wine; these stay the platform gate |

A + B: 103 of 223 binaries (46 %) need no Windows. C + D1: 30 (13 %) need a host seam first. P: 90 (40 %) are
platform-specific.

Where they are defined: 13 of the 14 combat binaries (`src/combat/**/tests/*.cmake`) are A or B; `test_combat_host_windows` is
P. 88 of the 103 A and B binaries are defined in `src/runtime/CMakeLists.txt`, which the host build does not configure, and 2 in
`src/core/maps.cmake`.

Host dependencies beyond gtest, nlohmann-json, yaml-cpp and zlib, among the 103: protobuf for 5, zstd for 3 (the
`tools/quest-host-deps` tree has neither).

## Not shown

- A class A or B binary is a candidate until it builds and passes on the host; five have. The scan reads names, so a
  Windows call spelled through a macro, or a header pulled in by a third-party header (gtest's own includes a Windows header
  on Windows), is not seen by it; the host build's `-Werror` compile is the check that catches those.
- That a test passes on the host says nothing about the MinGW build's code generation (the `__fastcall` and `__declspec`
  spellings, the Windows CRT); the binaries keep building for MinGW in `just test-auth-unit`.
- Behaviour that depends on the data model is not shown equal between the two builds by passing on one: the host is LP64
  (`long` is 8 bytes, `wchar_t` 4) and Windows LLP64 (`long` 4 bytes, `wchar_t` 2), so a layout or a wide-string test can
  pass on one and fail on the other. A test that pins the game's layout with fixed-width types and `static_assert` holds on
  both.

## Per binary

| Target | Class | Defined in | What couples it to Windows | Other host deps |
|---|---|---|---|---|
| `test_announcer_callouts` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_arena_round_time` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_arena_rules_hook` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_arena_rules_hook.cpp` (the test's own `<winsock2.h>` and `<windows.h>`), `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_asset_cache` | P | `src/runtime/CMakeLists.txt` | `src/runtime/patch/asset_cache.cpp`, `src/runtime/tests/test_asset_cache.cpp` |  |
| `test_asset_registry` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `sdk/include/nevr/plugin_interface.h` |  |
| `test_barrier_copies` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_behavioral` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/compat/ws_bridge.cpp`, `src/runtime/ext/plugin_loader.cpp` and 13 more | curl, ixwebsocket, minhook, zstd |
| `test_boot_log_routing` | P | `src/runtime/CMakeLists.txt` | `src/runtime/log/run_log_writer.h` |  |
| `test_bootstrap_attach` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 13 more | minhook |
| `test_bootstrap_attach_static` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 12 more | minhook |
| `test_bootstrap_diagnostics` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_broadcaster_allow_incoming` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/log/run_log_writer.h` | minhook |
| `test_callback_unregistration` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `src/abi/echovr.h`, `src/core/pch.h` |  |
| `test_capture_scores` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_capture_time` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_cargo_pin_edge` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` | zstd |
| `test_cargo_session_pin` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_cdn_config` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_cdn_start_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_cli_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_clock_pause` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_cmdline_strip` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_cmdline_waiver` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_combat_bullet_spawn` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_combat_cat_compat` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/combat/plugin_compat.cpp`, `src/runtime/hook/hook_guard.cpp` and 3 more | minhook |
| `test_combat_edge` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/combat_edge_test.cpp` (the test's own `<winsock2.h>` and `<windows.h>`), `src/abi/echovr_functions.h` |  |
| `test_combat_host (built and run on the host)` | B | `src/combat/tests/combat_host_test.cmake` | only `#ifdef _WIN32` branches: `sdk/include/nevr/plugin_interface.h` |  |
| `test_combat_host_windows` | P | `src/combat/tests/combat_host_windows_test.cmake` | `src/combat/tests/combat_host_windows_test.cpp` | protobuf |
| `test_combat_level_class` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_combat_match_type` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_combat_messages` | A | `src/combat/tests/combat_messages_test.cmake` |  |  |
| `test_combat_settings` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_combat_shipped_settings` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_combat_write_gate` | P | `src/runtime/CMakeLists.txt` | `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h`, `src/runtime/tests/test_combat_write_gate.cpp` |  |
| `test_config_alias` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_config_alias_hook` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/process_memory.h`, `src/runtime/lifecycle/readable_memory.h` | minhook |
| `test_content_pack` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/content/content_pack.cpp`, `src/runtime/hook/hook_guard.cpp` and 2 more | minhook |
| `test_coop_ai_trace` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_core_ffi` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_crash_recovery` | P | `src/runtime/CMakeLists.txt` | `sdk/include/nevr/pc/resource_registry.h`, `src/runtime/hook/near_alloc.h`, `src/runtime/hook/process_memory.h` and 3 more |  |
| `test_crash_send` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/run_root.h` |  |
| `test_credential_cache_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_cxx_standard` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_deadlock_monitor` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_dll_load_hook` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/lifecycle/boot_hook_policy.h` and 3 more | minhook |
| `test_dot_script` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_dot_trigger` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_drone_kill_targets` | A | `src/combat/drone/tests/drone_kill_targets_test.cmake` |  |  |
| `test_drone_muzzle_targets` | A | `src/combat/drone/tests/drone_muzzle_targets_test.cmake` |  |  |
| `test_drone_script` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/combat/drone_script.cpp`, `src/runtime/hook/hook_guard.cpp` and 3 more | minhook |
| `test_dronekill_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_dronemuzzle_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_early_quit_feature_flags` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_early_quit_lockout` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_ec_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_ecfx_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_env_windows` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_env_windows.cpp` | curl |
| `test_equipment_refire` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_evr_codec` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_export_trace` | P | `src/runtime/CMakeLists.txt` | `src/runtime/hook/export_trace_thunk.cpp`, `src/runtime/hook/export_tracer.cpp`, `src/runtime/tests/export_trace_fixture.cpp` and 1 more |  |
| `test_fire_bullet_local (built and run on the host)` | A | `src/combat/drone/tests/fire_bullet_local_test.cmake` |  |  |
| `test_follow_record` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_frame_stats` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_friend_request_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_game_folder_redirect` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/modules/platform-compat/src/game_folder_redirect.cpp`, `src/runtime/hook/hook_guard.cpp` and 2 more | minhook |
| `test_game_folder_redirect_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_game_image_guard` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_game_image_guard.cpp` |  |
| `test_gear_controller` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_get_weapon_slot (built and run on the host)` | A | `src/combat/medigun/tests/cr15_net_player_equipment_cs_get_weapon_slot_test.cmake` |  |  |
| `test_gpu_score` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_guild_picker` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_heal_bubble_update_targets` | A | `src/combat/medigun/tests/heal_bubble_update_targets_test.cmake` |  |  |
| `test_hooking` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/tests/test_hooking.cpp` | minhook |
| `test_host_crash` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 13 more | minhook |
| `test_host_crash_capture` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_host_crash_report` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_host_crash_send` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 10 more | minhook |
| `test_host_exports` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 10 more | minhook |
| `test_host_json` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 10 more | minhook |
| `test_host_minidump` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/host_crash/minidump.h`, `src/runtime/tests/test_host_minidump.cpp` |  |
| `test_host_rendezvous` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 12 more | minhook |
| `test_host_runtime_load` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_host_runtime_verify` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 12 more | minhook |
| `test_host_stop_line` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 12 more | minhook |
| `test_host_update_swap` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_http_port_scan` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_installed_levels` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/run_root.h` | protobuf, zstd |
| `test_invite_answer_apply` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_invite_answer_apply.cpp` (the test's own `<winsock2.h>`), `src/abi/echovr_functions.h` | curl |
| `test_invite_answer_text` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_invite_choices` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_invite_join` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `src/abi/echovr.h` |  |
| `test_invite_service` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/loopback_http_server.h` | curl |
| `test_invite_transport` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/loopback_http_server.h` | curl |
| `test_invite_wizard` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_invite_worker` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_join_hold` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_launcher_core` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_launcher_core.cpp` |  |
| `test_legacy_codec` | A | `src/runtime/CMakeLists.txt` |  | zstd |
| `test_legacy_session` | A | `src/runtime/CMakeLists.txt` |  | zstd |
| `test_libovr_stub` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_libovr_stub.cpp` |  |
| `test_load_and_apply_item_targets` | A | `src/combat/item_use/tests/load_and_apply_item_targets_test.cmake` |  |  |
| `test_load_timing_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_loading_tips` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_lobby_failure_message` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_lobby_full_backoff` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_lobby_settings_hook` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_loc_script` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/combat/drone_script.cpp`, `src/runtime/combat/loc_script.cpp` and 3 more | minhook |
| `test_log_send` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/run_root.h` |  |
| `test_login_redirect_override` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_login_refusal` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_map_channel_rules` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_derive` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` | zstd |
| `test_map_hold` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` | minhook |
| `test_map_index` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_manifest` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_probe` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_map_probe.cpp` (the test's own `<winsock2.h>` and `<windows.h>`), `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_request` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_run` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_script_check` | A | `src/core/maps.cmake` |  |  |
| `test_map_scripts` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/content/content_pack.cpp`, `src/runtime/content/script_provider.cpp` and 3 more | curl, minhook |
| `test_map_session_pin` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_map_session_pin.cpp` |  |
| `test_map_session_pin_core` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_map_swap` | D1 | `src/core/maps.cmake` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_match_control_announce_rules` | A | `src/combat/match_control/tests/match_control_announce_rules_test.cmake` |  |  |
| `test_match_control_asks_rules` | B | `src/combat/match_control/tests/match_control_asks_rules_test.cmake` | only `#ifdef _WIN32` branches: `sdk/include/nevr/plugin_interface.h` |  |
| `test_medigun_rules (built and run on the host)` | A | `src/combat/medigun/tests/medigun_rules_test.cmake` |  |  |
| `test_medigun_targets` | A | `src/combat/medigun/tests/medigun_targets_test.cmake` |  |  |
| `test_menu_version_label` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_messages` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_messages.cpp` (the test's own `<winsock2.h>`), `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h` | protobuf |
| `test_mic_dsp` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_mic_lifecycle` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_nevr_config` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_nevr_config.cpp` (the test's own `<windows.h>`), `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_nevr_config_set` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_nevr_root` | P | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/nevr_root_move.cpp`, `src/runtime/tests/test_nevr_root.cpp` |  |
| `test_new_unlocks_clear` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_nt_path_log` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_orb_pause` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_party_follow_dedup` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_party_leave_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_party_share_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_payload_speed_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_peer_dispatch_rules` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `sdk/include/nevr/plugin_interface.h` | protobuf |
| `test_peer_message` | P | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/readable_memory.h`, `src/runtime/tests/peer_message_test.cpp` | protobuf |
| `test_peer_message_rules` | A | `src/runtime/CMakeLists.txt` |  | protobuf |
| `test_peer_timeout_log` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_peer_timeout_log_targets` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_platform_compat_createdir` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/modules/platform-compat/src/game_folder_redirect.cpp`, `src/modules/platform-compat/src/platform_compat.cpp` and 3 more | minhook |
| `test_plugin_broadcast` | P | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/readable_memory.h` | protobuf |
| `test_plugin_load_plan` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_plugin_load_plan.cpp` |  |
| `test_plugin_signature` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 11 more | minhook |
| `test_plugin_tree` | P | `src/runtime/CMakeLists.txt` | `src/runtime/ext/plugin_tree.cpp`, `src/runtime/tests/test_plugin_tree.cpp` |  |
| `test_plugin_trust` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_plugin_trust.cpp` |  |
| `test_podium_pages` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/combat/podium_pages.cpp`, `src/runtime/hook/hook_guard.cpp` and 3 more | minhook |
| `test_point_rate` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_powerboost_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_process_damage_server_targets (built and run on the host)` | A | `src/combat/overcharge/tests/process_damage_server_targets_test.cmake` |  |  |
| `test_protobuf_transport` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.h` | ixwebsocket, protobuf |
| `test_queued_join_log` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_quit_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_registration_metadata` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` | protobuf, zstd |
| `test_render_config` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_render_config_hook` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_rendezvous` | P | `src/runtime/CMakeLists.txt` | `src/runtime/host/bootstrap_diagnostics.cpp`, `src/runtime/host/crash_capture.cpp`, `src/runtime/host/crash_report_host.cpp` and 13 more | minhook |
| `test_resource_sets` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `sdk/include/nevr/plugin_interface.h` | zstd |
| `test_rules_button` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_runtime_abi` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_runtime_abi.cpp` |  |
| `test_runtime_export_guard` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_scenario_early_quit` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_schannel_cred_guard` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `sdk/include/nevr/pc/nevr_common.h`, `src/abi/echovr.h` |  |
| `test_script_guard` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_script_hooks` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/combat/drone_script.cpp`, `src/runtime/hook/hook_guard.cpp` and 3 more | minhook |
| `test_script_image_rules` | A | `src/core/maps.cmake` |  |  |
| `test_sdk_pc_headers` | P | `src/runtime/CMakeLists.txt` | `sdk/include/nevr/pc/hook_manager.h`, `sdk/include/nevr/pc/safe_memory.h`, `src/runtime/tests/test_sdk_pc_headers.cpp` | minhook |
| `test_self_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_self_provenance` | P | `src/runtime/CMakeLists.txt` | `src/runtime/ext/self_provenance.cpp` |  |
| `test_server_bots` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_server_context` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_server_features` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_server_frame_wait` | P | `src/runtime/CMakeLists.txt` | `src/runtime/patch/server_frame_wait_env.h` |  |
| `test_server_log` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `src/core/run_id.h` |  |
| `test_server_session_envelopes` | C | `src/runtime/CMakeLists.txt` | `src/runtime/server/guid_text.h`, `src/runtime/tests/test_server_session_envelopes.cpp` | protobuf |
| `test_server_team_size` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_server_team_size.cpp` |  |
| `test_serverdb_uri` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_boot_replay.cpp` | curl |
| `test_service_config` | P | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/config_yaml_source.cpp`, `src/runtime/tests/stable_string_pool_fixture.cpp`, `src/runtime/tests/test_stable_string_pool.cpp` |  |
| `test_service_map` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_session_demand_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_session_router` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_session_unregister` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.h` | ixwebsocket, protobuf |
| `test_shared_magazine` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_social_facade` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h` | minhook, zstd |
| `test_socket_role` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_spin_wait_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_splash_skip` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_station_cells` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_station_icon_keys` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_status_redirect_check` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_stock_source` | P | `src/runtime/CMakeLists.txt` | `src/runtime/cargo/stock_source.cpp`, `src/runtime/tests/stock_source_test.cpp` | curl, zstd |
| `test_symbol_hash` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_symcache` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_system_module_loader` | P | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/system_module_loader.cpp`, `src/runtime/lifecycle/system_module_loader.h`, `src/runtime/tests/test_system_module_loader.cpp` |  |
| `test_team_ready` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_telemetry_events` | A | `src/runtime/CMakeLists.txt` |  | protobuf, `__fastcall` (no host spelling) |
| `test_telemetry_game_properties` | A | `src/runtime/CMakeLists.txt` |  | protobuf, `__fastcall` (no host spelling) |
| `test_telemetry_game_type` | A | `src/runtime/CMakeLists.txt` |  | protobuf |
| `test_telemetry_snapshot_store` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_telemetry_stats` | A | `src/runtime/CMakeLists.txt` |  | `__fastcall` (no host spelling) |
| `test_token_auth` | D1 | `src/runtime/CMakeLists.txt` | `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` | curl |
| `test_ui_text` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_ui_texture_mips` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_unlock_time` | P | `src/runtime/CMakeLists.txt` | `src/core/hooking.h`, `src/runtime/hook/hook_guard.cpp`, `src/runtime/hook/process_memory.h` and 2 more | minhook |
| `test_update_core_link` | C | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_update_core_link.cpp` |  |
| `test_update_fs_win32` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_update_fs_win32.cpp` |  |
| `test_update_worker` | D1 | `src/runtime/CMakeLists.txt` | `src/runtime/lifecycle/update_fs_win32.cpp` |  |
| `test_upnp_announce` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_url_diagnostics` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_veilnet_gate` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_veilnet_rules` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_wall_script` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_wall_script.cpp` (the test's own `<winsock2.h>`), `src/abi/echovr_functions.cpp`, `src/abi/echovr_functions.h`, `src/core/owned_remove_win32.cpp` |  |
| `test_websocket_client_auth` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/test_websocket_client_auth.cpp` (the test's own `<winsock2.h>` and `<ws2tcpip.h>`), `src/abi/echovr_functions.h` | ixwebsocket |
| `test_websocket_frame` | B | `src/runtime/CMakeLists.txt` | only `#ifdef _WIN32` branches: `src/abi/echovr.h` |  |
| `test_windows_map_fs` | P | `src/runtime/CMakeLists.txt` | `src/runtime/tests/windows_map_fs_test.cpp` | curl |
| `test_xpid_patch` | A | `src/runtime/CMakeLists.txt` |  |  |
| `test_yaml_config` | A | `src/runtime/CMakeLists.txt` |  |  |
