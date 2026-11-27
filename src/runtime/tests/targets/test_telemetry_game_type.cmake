    # #990, #996: the capture header's game type is the settings JSON's gametype, else the lobby type (telemetry_game_type.cpp).
    add_executable(test_telemetry_game_type tests/test_telemetry_game_type.cpp server/telemetry_game_type.cpp)
    set_target_properties(test_telemetry_game_type PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_telemetry_game_type PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_telemetry_game_type PRIVATE GTest::gtest GTest::gtest_main nevr_api
      nevr::plugin_sdk nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_telemetry_game_type DISCOVERY_MODE PRE_TEST)
