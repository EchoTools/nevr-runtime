    # The host's verdict on nevr-runtime.dll (ADR 0012 step 3, #854): the decision table and the detour over real
    # staged files, signed by tools/gen_plugin_signature_fixtures.py (NEVR_SIGFIX_DIR; the rendezvous runtime
    # stand-in is the file it signs).
    add_executable(test_host_runtime_verify tests/test_host_runtime_verify.cpp)

    target_compile_options(test_host_runtime_verify PRIVATE -Werror)

    target_link_libraries(test_host_runtime_verify PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_runtime_verify DISCOVERY_MODE PRE_TEST)
