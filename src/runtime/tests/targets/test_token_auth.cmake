    # CachedAuthToken claim parsing is header-only production code. Keep it in
    # a small independent executable so JWT regressions do not require the
    # network-facing token-auth module or a live Nakama service.
    add_executable(test_token_auth
      tests/test_token_auth.cpp)

    set_source_files_properties(tests/test_token_auth.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_token_auth PRIVATE NEVR_TEST_HOOKS)

    target_include_directories(test_token_auth PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_SOURCE_DIR}/src/modules/token-auth/src)

    target_link_libraries(test_token_auth PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json nevr_token_auth_test_hooks)

    gtest_discover_tests(test_token_auth DISCOVERY_MODE PRE_TEST)
