    add_executable(test_host_crash_capture tests/test_host_crash_capture.cpp)

    target_compile_options(test_host_crash_capture PRIVATE -Werror)

    target_link_libraries(test_host_crash_capture PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_crash_capture DISCOVERY_MODE PRE_TEST)
