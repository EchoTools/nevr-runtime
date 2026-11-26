    # The host's POST (host/crash_send_winhttp.cpp): WinHTTP loaded by name, against a loopback server. nevr_host_core
    # holds the production unit, built with the host's own flags.
    add_executable(test_host_crash_send tests/test_host_crash_send.cpp)

    set_source_files_properties(tests/test_host_crash_send.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_host_crash_send PRIVATE -Werror)

    target_link_libraries(test_host_crash_send PRIVATE nevr_host_core GTest::gtest GTest::gtest_main ws2_32)

    gtest_discover_tests(test_host_crash_send DISCOVERY_MODE PRE_TEST)
