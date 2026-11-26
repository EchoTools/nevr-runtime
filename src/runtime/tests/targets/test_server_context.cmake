    # Issue #38: entrant accessors read the lobby's live entrant array.
    add_executable(test_server_context
      tests/test_server_context.cpp
      server/server_context.cpp)

    set_source_files_properties(tests/test_server_context.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_server_context PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_server_context PRIVATE GTest::gtest GTest::gtest_main nevr_core ws2_32)

    gtest_discover_tests(test_server_context DISCOVERY_MODE PRE_TEST)
