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
