    # The ServerDB token a registration waits for, minted off the game thread (server/serverdb_token_wait.h).
    add_executable(test_serverdb_token_wait
      tests/test_serverdb_token_wait.cpp
      server/serverdb_token_wait.cpp)
    set_target_properties(test_serverdb_token_wait PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_serverdb_token_wait PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_serverdb_token_wait PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_serverdb_token_wait DISCOVERY_MODE PRE_TEST)
