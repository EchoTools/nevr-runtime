    # peer_dispatch_rules_test.cpp (brief 10 G1a, header-only compat/peer_dispatch_rules.h and the typed envelope codec of
    # compat/peer_message_rules.h): the handler table for plugin messages on the game's broadcaster, and the bound of a typed body.
    add_executable(test_peer_dispatch_rules tests/peer_dispatch_rules_test.cpp)

    set_source_files_properties(tests/peer_dispatch_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_peer_dispatch_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_peer_dispatch_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api
      nevr::plugin_sdk)

    gtest_discover_tests(test_peer_dispatch_rules DISCOVERY_MODE PRE_TEST)
