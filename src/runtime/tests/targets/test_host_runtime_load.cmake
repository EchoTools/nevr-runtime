    add_executable(test_host_runtime_load tests/test_host_runtime_load.cpp)

    target_compile_options(test_host_runtime_load PRIVATE -Werror)

    target_link_libraries(test_host_runtime_load PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_runtime_load DISCOVERY_MODE PRE_TEST)
