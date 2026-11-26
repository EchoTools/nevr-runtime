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
