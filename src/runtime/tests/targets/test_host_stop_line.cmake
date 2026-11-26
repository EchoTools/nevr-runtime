    # The one console line the host writes when it stops the game or leaves it running without the runtime (#1252).
    add_executable(test_host_stop_line tests/test_host_stop_line.cpp)

    target_compile_options(test_host_stop_line PRIVATE -Werror)

    target_link_libraries(test_host_stop_line PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_stop_line DISCOVERY_MODE PRE_TEST)
