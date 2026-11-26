    # The host's sixteen export thunks: the shipped file (host/runtime_exports.cpp) is one of the host units the
    # library holds, and the test pulls it from there.
    add_executable(test_host_exports tests/test_host_exports.cpp)

    set_source_files_properties(tests/test_host_exports.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_host_exports PRIVATE -Werror)

    target_link_libraries(test_host_exports PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_exports DISCOVERY_MODE PRE_TEST)
