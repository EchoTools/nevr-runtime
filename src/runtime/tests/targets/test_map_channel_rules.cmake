    # The PC map channel's own decisions (content/map_channel_rules.h) over the real fetch queue.
    set(_map_channel_rules_test_sources tests/test_map_channel_rules.cpp "${CMAKE_SOURCE_DIR}/src/core/map_fetch_queue.cpp")

    add_executable(test_map_channel_rules ${_map_channel_rules_test_sources})

    set_source_files_properties(${_map_channel_rules_test_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_map_channel_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_map_channel_rules PRIVATE GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json nevr::plugin_sdk)

    gtest_discover_tests(test_map_channel_rules DISCOVERY_MODE PRE_TEST)
