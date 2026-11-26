    # Telemetry property keys pinned to the CSymbol64 of their names, and the getters' owner and key (#915);
    # the game's state symbols to the telemetry status enum (#921).
    add_executable(test_telemetry_game_properties tests/test_telemetry_game_properties.cpp)

    set_source_files_properties(tests/test_telemetry_game_properties.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_telemetry_game_properties PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_telemetry_game_properties PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main nevr_api)

    gtest_discover_tests(test_telemetry_game_properties DISCOVERY_MODE PRE_TEST)
