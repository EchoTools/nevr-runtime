    # ADR 0048 decision 6: the map script provider and its install half over synthetic DLL images the test builds in a temporary
    # folder, beside a real content pack and the real load rewriters. The resource-set script waiver is the test's own recorder.
    # Links the real Log(). No game file is read.
    set(_map_scripts_test_sources tests/test_map_scripts.cpp content/script_provider.cpp content/map_scripts_install.cpp
      content/content_json.cpp content/content_pack.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp
      content/cdn_scripts_install.cpp log/boot_log_tee.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/curl_transfer.cpp")

    add_executable(test_map_scripts ${_map_scripts_test_sources})

    set_target_properties(test_map_scripts PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_compile_definitions(test_map_scripts PRIVATE NEVR_USE_MINHOOK)

    target_include_directories(test_map_scripts PRIVATE ${CMAKE_SOURCE_DIR}/src)

    # A rekey's copy is written through the PC Env's atomic write (cdn/env_windows.cpp), which needs libcurl, ws2_32 and BCrypt.
    target_link_libraries(test_map_scripts PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core nlohmann_json::nlohmann_json
      CURL::libcurl ws2_32)

    gtest_discover_tests(test_map_scripts DISCOVERY_MODE PRE_TEST)
