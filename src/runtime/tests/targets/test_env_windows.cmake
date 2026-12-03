    # The CDN's PC edge (src/cdn/env_windows.cpp) on a temp directory: files, SHA-256, device facts and the clock. No network.
    # env_windows.cpp's GETs run through CurlMultiGets (cdn/curl_transfer.cpp), so that file links with it.
    add_executable(test_env_windows tests/test_env_windows.cpp "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/curl_transfer.cpp")
    set_target_properties(test_env_windows PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_env_windows PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_env_windows PRIVATE GTest::gtest GTest::gtest_main nevr_core CURL::libcurl ws2_32)

    gtest_discover_tests(test_env_windows DISCOVERY_MODE PRE_TEST)
