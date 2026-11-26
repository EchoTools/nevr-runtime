    add_executable(test_host_rendezvous tests/test_host_rendezvous.cpp)

    target_compile_options(test_host_rendezvous PRIVATE -Werror)

    target_link_libraries(test_host_rendezvous PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_rendezvous DISCOVERY_MODE PRE_TEST)
