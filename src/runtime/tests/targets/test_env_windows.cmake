    # The CDN's PC edge (src/cdn/env_windows.cpp) on a temp directory: files, SHA-256, device facts and the clock. No network.
    add_executable(test_env_windows tests/test_env_windows.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp")

    set_source_files_properties(tests/test_env_windows.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_env_windows PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_env_windows PRIVATE GTest::gtest GTest::gtest_main nevr_core CURL::libcurl ws2_32)

    gtest_discover_tests(test_env_windows DISCOVERY_MODE PRE_TEST)
