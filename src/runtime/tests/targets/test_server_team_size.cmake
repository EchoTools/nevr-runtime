    # #1422: a server's match team size, its two checked-patch sites driven on buffers (server_team_size.h).
    add_executable(test_server_team_size tests/test_server_team_size.cpp)

    set_source_files_properties(tests/test_server_team_size.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_server_team_size PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_server_team_size PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_server_team_size DISCOVERY_MODE PRE_TEST)
