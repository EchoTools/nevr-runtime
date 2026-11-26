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
