    # test_registration_roundtrip.cpp (#46): the registration against a local fake ServerDB.
    add_executable(test_protobuf_transport
      tests/test_protobuf_transport.cpp
      tests/test_registration_roundtrip.cpp
      server/registration_envelope.cpp
      server/protobuf_transport.cpp
      server/websocket_frame.cpp
      log/url_diagnostics.cpp
      server/websocket_client.cpp)

    set_source_files_properties(tests/test_protobuf_transport.cpp tests/test_registration_roundtrip.cpp server/registration_envelope.cpp server/installed_levels.cpp server/protobuf_transport.cpp log/url_diagnostics.cpp server/websocket_client.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_protobuf_transport PRIVATE NEVR_TEST_HOOKS)

    target_include_directories(test_protobuf_transport PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_protobuf_transport PRIVATE GTest::gtest GTest::gtest_main nevr_api ixwebsocket::ixwebsocket CURL::libcurl ws2_32)

    gtest_discover_tests(test_protobuf_transport DISCOVERY_MODE PRE_TEST)
