    # The host's own crash report (host/crash_report_host.cpp, #1689): a crash the runtime does not report leaves a report
    # the sender reads. The unit is the one BugSplat64.dll carries (nevr_host_core).
    add_executable(test_host_crash_report tests/test_host_crash_report.cpp)

    set_source_files_properties(tests/test_host_crash_report.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_host_crash_report PRIVATE -Werror)

    target_link_libraries(test_host_crash_report PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_crash_report DISCOVERY_MODE PRE_TEST)
