    # The custom-map probes' game-free half (probe/probe_logic.cpp): the config reader, the level diff, the P-SUBLEVEL matcher,
    # the P-SKEW client and the P-RULES store check. Nothing is hooked.
    add_executable(test_map_probe tests/test_map_probe.cpp probe/probe_logic.cpp)

    set_source_files_properties(tests/test_map_probe.cpp probe/probe_logic.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_map_probe PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_map_probe PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk)

    gtest_discover_tests(test_map_probe DISCOVERY_MODE PRE_TEST)
