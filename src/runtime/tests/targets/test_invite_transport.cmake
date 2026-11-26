    # #1156, docs/adr/0017: the invite transport (patch/invite_transport.h, patch/invite_transport_curl.cpp): libcurl against a
    # scripted loopback server.
    add_executable(test_invite_transport tests/test_invite_transport.cpp patch/invite_transport_curl.cpp)

    set_source_files_properties(tests/test_invite_transport.cpp patch/invite_transport_curl.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_invite_transport PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_invite_transport PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl ws2_32)

    gtest_discover_tests(test_invite_transport DISCOVERY_MODE PRE_TEST)
