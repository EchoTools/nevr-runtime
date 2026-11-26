    # peer_message_test.cpp (#2365): the PC half (compat/peer_message.cpp) against a fake game context, a fake broadcaster and a
    # fake GetAuthorityPeer: when it listens, who it greets and answers, what it refuses and logs.
    add_executable(test_peer_message tests/peer_message_test.cpp compat/peer_message.cpp)

    set_source_files_properties(tests/peer_message_test.cpp compat/peer_message.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_peer_message PRIVATE -Werror)

    target_include_directories(test_peer_message PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_peer_message PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api nevr_core
      nevr::plugin_sdk)

    gtest_discover_tests(test_peer_message DISCOVERY_MODE PRE_TEST)
