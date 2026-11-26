    # peer_message_rules_test.cpp (#2365, header-only compat/peer_message_rules.h): the codec of nEVR's control messages on
    # the game's broadcaster and each rule that refuses one.
    add_executable(test_peer_message_rules tests/peer_message_rules_test.cpp)

    set_source_files_properties(tests/peer_message_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_peer_message_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_peer_message_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api
      nevr::plugin_sdk)

    gtest_discover_tests(test_peer_message_rules DISCOVERY_MODE PRE_TEST)
