    # Self-update's swap at start (ADR 0024, section 4; #2104): the lock, the vocabulary, the journal and its recovery,
    # over real files in a temporary nevr root and the signed fixtures of NEVR_SIGFIX_DIR.
    add_executable(test_host_update_swap tests/test_host_update_swap.cpp)

    target_compile_options(test_host_update_swap PRIVATE -Werror)

    target_link_libraries(test_host_update_swap PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_update_swap DISCOVERY_MODE PRE_TEST)
