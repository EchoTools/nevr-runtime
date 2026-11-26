    # Issue #39: the bearer header presented on ixwebsocket's automatic reconnect,
    # driven against a scripted loopback upgrade server.
    # #114: BearerReconnectAuth (the telemetry socket's equivalent) rides in this executable.
    add_executable(test_websocket_client_auth
      tests/test_websocket_client_auth.cpp
      server/bearer_reconnect_auth.cpp
      server/websocket_client.cpp
      server/websocket_frame.cpp
      log/url_diagnostics.cpp)

    set_source_files_properties(tests/test_websocket_client_auth.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_websocket_client_auth PRIVATE NEVR_TEST_HOOKS)

    target_include_directories(test_websocket_client_auth PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_websocket_client_auth PRIVATE
      GTest::gtest GTest::gtest_main ixwebsocket::ixwebsocket CURL::libcurl ws2_32)

    gtest_discover_tests(test_websocket_client_auth DISCOVERY_MODE PRE_TEST)
