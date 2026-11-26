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
    "host/file_digest.cpp"
    # docs/adr/0048: the PC's nevr_maps::MapFs, the map channel's file seam (its Env is nevr_cdn::WindowsEnv, env_windows.cpp).
    "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp"
    # docs/adr/0048 (the recipes): the player's own stock, read for a map's recipe rebuild; the shared half is core/stock_source.cpp.
    "${CMAKE_SOURCE_DIR}/src/core/stock_source.cpp"
    "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
    "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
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
)

set(PATCHES_HEADERS
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_env.h"
    "${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.h"
    "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.h"
)

add_library(nevr_runtime SHARED ${PATCHES_SOURCES} ${PATCHES_HEADERS})

# The patch sources and headers are this directory's files: src/runtime/patch/CMakeLists.txt adds them to nevr_runtime by glob,
# so a new patch file needs no edit here.
add_subdirectory(patch)
add_subdirectory(compat)
add_subdirectory(cargo)
add_subdirectory(frame)
add_subdirectory(combat)
add_subdirectory(content)
add_subdirectory(log)
add_subdirectory(hook)
add_subdirectory(ext)
add_subdirectory(server)
add_subdirectory(lifecycle)
# The PC bindings of the combat core's imported bodies (ADR 0050 section 10) are not listed here. A binding is
# combat/bindings/<stem>.cpp with <stem>.cmake beside it, and cmake/NevrRuntimeBindings.cmake adds it to nevr_runtime with its
# own per-source flags; a source with no fragment, or a fragment that registers nothing, stops the configure.
include("${CMAKE_SOURCE_DIR}/cmake/NevrRuntimeBindings.cmake")
nevr_runtime_collect_bindings("${CMAKE_CURRENT_SOURCE_DIR}/combat/bindings")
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
include(tests/targets/test_game_image_guard.cmake)

include(tests/targets/test_runtime_abi.cmake)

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

include(tests/targets/test_bootstrap_attach_host.cmake)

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

include(tests/targets/test_bootstrap_attach_runtime_missing_entry.cmake)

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

include(tests/targets/test_bootstrap_attach_static.cmake)
    target_link_libraries(test_bootstrap_attach_static PRIVATE test_bootstrap_attach_host
      nlohmann_json::nlohmann_json)

include(tests/targets/test_bootstrap_attach.cmake)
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

include(tests/targets/test_host_json.cmake)

include(tests/targets/test_host_stop_line.cmake)

include(tests/targets/test_console_color_rules.cmake)

include(tests/targets/test_bootstrap_diagnostics.cmake)

include(tests/targets/test_host_crash_capture.cmake)

include(tests/targets/test_host_runtime_load.cmake)

include(tests/targets/test_host_rendezvous.cmake)

include(tests/targets/test_host_runtime_verify.cmake)

include(tests/targets/test_host_update_swap.cmake)

include(tests/targets/test_host_exports.cmake)

include(tests/targets/test_host_minidump.cmake)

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

include(tests/targets/test_host_crash_shim.cmake)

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

include(tests/targets/test_host_crash_runtime_missing_entry.cmake)

include(tests/targets/test_host_crash.cmake)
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

include(tests/targets/test_rendezvous_host.cmake)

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

include(tests/targets/test_rendezvous.cmake)
    add_dependencies(test_rendezvous
      test_rendezvous_host
      test_rendezvous_runtime_good
      test_rendezvous_runtime_reenter)

include(tests/targets/test_export_trace.cmake)
    # A stand-in module the test loads: named pnsrad.dll (the tracer identifies a platform DLL by file name),
    # with a code export and a data export, in its own directory next to the test.
    add_library(nevr_export_trace_fixture MODULE tests/export_trace_fixture.cpp)
    set_target_properties(nevr_export_trace_fixture PROPERTIES PREFIX "" OUTPUT_NAME "pnsrad"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/export-trace-fixture"
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/export-trace-fixture")
    set_source_files_properties(tests/export_trace_fixture.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

include(tests/targets/test_system_module_loader.cmake)

include(tests/targets/test_websocket_frame.cmake)

include(tests/targets/test_protobuf_transport.cmake)
    if(MINGW)
      add_dependencies(test_protobuf_transport nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_protobuf_transport PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_websocket_client_auth.cmake)
    if(MINGW)
      add_dependencies(test_websocket_client_auth nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_websocket_client_auth PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_url_diagnostics.cmake)

    # test_main_thread_handoff.cpp (GH #44) rides in this executable, so the
    # existing `just test-auth-unit` loop runs it with no recipe change.

include(tests/targets/test_serverdb_uri.cmake)

include(tests/targets/test_installed_levels.cmake)

include(tests/targets/test_libovr_stub.cmake)

include(tests/targets/test_launcher_core.cmake)

include(tests/targets/test_telemetry_game_type.cmake)

include(tests/targets/test_telemetry_stats.cmake)

include(tests/targets/test_arena_rules_hook.cmake)

include(tests/targets/test_config_alias_hook.cmake)

include(tests/targets/test_map_hold.cmake)
include(tests/targets/test_map_channel_rules.cmake)
include(tests/targets/test_server_team_size.cmake)

include(tests/targets/test_server_frame_wait.cmake)

include(tests/targets/test_broadcaster_allow_incoming.cmake)

include(tests/targets/test_script_guard.cmake)
include(tests/targets/test_station_cells.cmake)

include(tests/targets/test_dot_script.cmake)

include(tests/targets/test_dot_trigger.cmake)

include(tests/targets/test_barrier_copies.cmake)

include(tests/targets/test_loc_script.cmake)

include(tests/targets/test_wall_script.cmake)

include(tests/targets/test_podium_pages.cmake)

include(tests/targets/test_shared_magazine.cmake)

include(tests/targets/test_orb_pause.cmake)

include(tests/targets/test_clock_pause.cmake)

include(tests/targets/test_announcer_callouts.cmake)

include(tests/targets/test_point_rate.cmake)

include(tests/targets/test_drone_script.cmake)

include(tests/targets/test_capture_scores.cmake)

include(tests/targets/test_capture_time.cmake)

include(tests/targets/test_unlock_time.cmake)

include(tests/targets/test_team_ready.cmake)

include(tests/targets/test_rules_button.cmake)

include(tests/targets/test_script_hooks.cmake)

include(tests/targets/test_render_config_hook.cmake)

include(tests/targets/test_serverdb_token_wait.cmake)

include(tests/targets/test_server_context.cmake)

include(tests/targets/test_session_unregister.cmake)
    if(MINGW)
      add_dependencies(test_session_unregister nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_session_unregister PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_telemetry_game_properties.cmake)

include(tests/targets/test_nevr_config.cmake)

include(tests/targets/test_nevr_config_set.cmake)

include(tests/targets/test_service_map.cmake)

include(tests/targets/test_cdn_config.cmake)

include(tests/targets/test_service_config.cmake)

include(tests/targets/test_stable_string_pool_fixture.cmake)

include(tests/targets/test_stable_string_pool_destructible_control.cmake)
    add_dependencies(test_service_config
      test_stable_string_pool_fixture
      test_stable_string_pool_destructible_control)

include(tests/targets/test_windows_map_fs.cmake)
    if(MINGW)
      add_dependencies(test_windows_map_fs nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_windows_map_fs PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_stock_source.cmake)
    if(MINGW)
      add_dependencies(test_stock_source nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_stock_source PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_asset_cache.cmake)

include(tests/targets/test_nevr_root.cmake)

include(tests/targets/test_crash_send.cmake)

include(tests/targets/test_log_send.cmake)

include(tests/targets/test_host_crash_send.cmake)

include(tests/targets/test_host_crash_report.cmake)

include(tests/targets/test_map_session_pin.cmake)

include(tests/targets/test_game_folder_redirect.cmake)

include(tests/targets/test_platform_compat_createdir.cmake)

include(tests/targets/test_invite_transport.cmake)

include(tests/targets/test_invite_service.cmake)

include(tests/targets/test_env_windows.cmake)
    if(MINGW)
      add_dependencies(test_env_windows nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_env_windows PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

include(tests/targets/test_invite_answer_apply.cmake)

    # Legacy <-> current translator (compat/legacy_codec.cpp): platform neutral like evr_codec, so it builds
    # and runs on its own. It is not part of BugSplat64.dll until the legacy mode wires it in.
    find_package(ZLIB REQUIRED)
include(tests/targets/test_legacy_codec.cmake)

include(tests/targets/test_sdk_pc_headers.cmake)

include(tests/targets/test_server_session_envelopes.cmake)

include(tests/targets/test_legacy_session.cmake)

include(tests/targets/test_resource_sets.cmake)

include(tests/targets/test_social_facade.cmake)

include(tests/targets/test_early_quit_feature_flags.cmake)

include(tests/targets/test_queued_join_log.cmake)

include(tests/targets/test_peer_message_rules.cmake)

include(tests/targets/test_peer_dispatch_rules.cmake)

include(tests/targets/test_telemetry_events.cmake)

include(tests/targets/test_peer_message.cmake)

include(tests/targets/test_plugin_broadcast.cmake)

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

include(tests/targets/test_lobby_settings_hook.cmake)

include(tests/targets/test_cmdline_strip.cmake)

include(tests/targets/test_map_probe.cmake)

include(tests/targets/test_scenario_early_quit.cmake)

include(tests/targets/test_hooking.cmake)

include(tests/targets/test_loading_tips.cmake)

include(tests/targets/test_dll_load_hook.cmake)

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

include(tests/targets/test_input_filter_hook.cmake)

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

include(tests/targets/test_registration_metadata.cmake)

include(tests/targets/test_content_pack.cmake)

include(tests/targets/test_map_scripts.cmake)
    if(MINGW)
      add_dependencies(test_map_scripts nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_map_scripts PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>)
    endif()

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
include(tests/targets/test_cargo_pin_edge.cmake)

include(tests/targets/test_boot_log_routing.cmake)

include(tests/targets/test_plugin_load_plan.cmake)

include(tests/targets/test_plugin_signature.cmake)

    # The unsigned DLLs those fixtures are made from (ADR 0041): the `sigfix_dlls` target builds them, and
    # gen_plugin_signature_fixtures.py is handed <bin>/sigfix.
    add_subdirectory(tests/sigfix)

include(tests/targets/test_plugin_tree.cmake)

include(tests/targets/test_update_worker.cmake)

include(tests/targets/test_update_fs_win32.cmake)

include(tests/targets/engine_pending_test.cmake)

    # The Rust core linked into a MinGW C++ binary and called from a worker thread (ADR 0024, "What is not known"): the same staticlib and
    # system libraries nevr-runtime.dll links.
    if(NEVR_UPDATE_CORE_ENABLED)
include(tests/targets/test_update_core_link.cmake)
    endif()

include(tests/targets/test_plugin_trust.cmake)

include(tests/targets/test_self_provenance.cmake)

include(tests/targets/test_behavioral.cmake)
    # Use the same minimal bcrypt import lib as the main nevr_runtime target.
    # mbedTLS (ixwebsocket TLS backend) needs BCryptGenRandom.
    if(MINGW)
      add_dependencies(test_behavioral nevr_runtime_bcrypt_minimal)
      target_link_libraries(test_behavioral PRIVATE
        $<LINK_LIBRARY:WHOLE_ARCHIVE,${CMAKE_CURRENT_BINARY_DIR}/stubs/libbcrypt.a>
      )
    endif()

include(tests/targets/test_plugin_future_api.cmake)
include(tests/targets/test_plugin_onframe.cmake)
    # #598: two builds of one fixture that logs through ctx->log, so a test can tell two plugins' ids apart.
    foreach(_logging_suffix a b)
include(tests/targets/test_plugin_logging_.cmake)
    endforeach()
include(tests/targets/test_plugin_level.cmake)
include(tests/targets/test_plugin_resources.cmake)
include(tests/targets/test_plugin_init_fail.cmake)
include(tests/targets/test_plugin_partial_init_fail.cmake)
include(tests/targets/test_plugin_info_keeper.cmake)
    # The entry-point prefix is Nevr; a plugin built before that exports Nvr. One fixture of each.
    foreach(_exports_fixture nevr deprecated)
include(tests/targets/test_plugin_.cmake)
    endforeach()
    add_dependencies(test_behavioral test_plugin_future_api test_plugin_onframe test_plugin_init_fail
      test_plugin_partial_init_fail test_plugin_info_keeper test_plugin_logging_a test_plugin_logging_b
      test_plugin_level test_plugin_resources
      test_plugin_nevr_exports test_plugin_deprecated_exports)

    # The guard the test uses to remove its own copies (RemoveCopies), on the Win32 implementation.
    set_source_files_properties(../core/owned_remove_win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

include(tests/targets/test_token_auth.cmake)

include(tests/targets/test_messages.cmake)

include(tests/targets/test_crash_recovery.cmake)

    # The runtime tests that compile no Windows header: one fragment per target in tests/native/ (its CMakeLists.txt says
    # how). Here they build for MinGW and `just test-auth-unit` runs them under Wine; the root CMakeLists.txt's
    # NEVR_HOST_UNIT_TESTS block adds the same directory, so `just test-native-unit` also builds and runs them natively.
    add_subdirectory(tests/native)
  endif()
endif()
