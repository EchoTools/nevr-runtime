    # #1156, docs/adr/0017: the invite service (patch/invite_service.cpp): config key, address check, transport and worker.
    add_executable(test_invite_service tests/test_invite_service.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp)

    set_source_files_properties(tests/test_invite_service.cpp patch/invite_service.cpp patch/invite_transport_curl.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_invite_service PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_invite_service PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json CURL::libcurl ws2_32)

    gtest_discover_tests(test_invite_service DISCOVERY_MODE PRE_TEST)
