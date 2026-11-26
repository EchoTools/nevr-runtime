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
