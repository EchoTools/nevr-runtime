    # test_lobby_settings_relay.cpp (#905, server/lobby_settings_relay.cpp) rides in this executable so the existing
    # `just test-auth-unit` loop runs it with no recipe change.
    add_executable(test_messages tests/test_messages.cpp tests/test_lobby_settings_relay.cpp server/messages.cpp
      server/session_success_dispatch.cpp server/lobby_settings_relay.cpp)

    set_source_files_properties(tests/test_messages.cpp tests/test_lobby_settings_relay.cpp server/messages.cpp
      server/session_success_dispatch.cpp server/lobby_settings_relay.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_messages PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_messages PRIVATE
      GTest::gtest GTest::gtest_main nevr_abi nevr_api nlohmann_json::nlohmann_json ZLIB::ZLIB ws2_32)

    gtest_discover_tests(test_messages DISCOVERY_MODE PRE_TEST)
