    # telemetry_events_test.cpp: the events a telemetry frame finds by comparing two snapshots (server/telemetry_events.h) and the game
    # status symbols' mapping (server/telemetry_game_status.h).
    add_executable(test_telemetry_events tests/telemetry_events_test.cpp)

    set_source_files_properties(tests/telemetry_events_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_telemetry_events PRIVATE -Werror)

    target_include_directories(test_telemetry_events PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_telemetry_events PRIVATE GTest::gtest GTest::gtest_main nevr_api)

    gtest_discover_tests(test_telemetry_events DISCOVERY_MODE PRE_TEST)
