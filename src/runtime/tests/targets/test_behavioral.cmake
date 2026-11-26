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

    target_link_libraries(test_behavioral PRIVATE
      GTest::gtest GTest::gtest_main nevr::plugin_sdk nevr_combat zstd::libzstd
      ixwebsocket::ixwebsocket nlohmann_json::nlohmann_json minhook CURL::libcurl
      ws2_32 psapi advapi32 crypt32
    )

    gtest_discover_tests(test_behavioral DISCOVERY_MODE PRE_TEST)
