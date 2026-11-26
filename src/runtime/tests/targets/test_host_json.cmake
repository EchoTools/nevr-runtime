    add_executable(test_host_json tests/test_host_json.cpp)

    set_source_files_properties(tests/test_host_json.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_host_json PRIVATE -Werror)

    target_link_libraries(test_host_json PRIVATE nevr_host_core GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_host_json DISCOVERY_MODE PRE_TEST)
