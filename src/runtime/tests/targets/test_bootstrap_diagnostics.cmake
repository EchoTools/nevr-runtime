    add_executable(test_bootstrap_diagnostics tests/test_bootstrap_diagnostics.cpp)

    target_compile_options(test_bootstrap_diagnostics PRIVATE -Werror)

    target_link_libraries(test_bootstrap_diagnostics PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_bootstrap_diagnostics DISCOVERY_MODE PRE_TEST)
