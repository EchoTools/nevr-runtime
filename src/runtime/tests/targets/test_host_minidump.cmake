    add_executable(test_host_minidump tests/test_host_minidump.cpp)

    target_compile_options(test_host_minidump PRIVATE -Werror)

    target_include_directories(test_host_minidump PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_host_minidump PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_minidump DISCOVERY_MODE PRE_TEST)
