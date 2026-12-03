    # docs/adr/0048: the PC's nevr_maps::MapFs (cdn/windows_map_fs.cpp) on a temp folder, through WindowsEnv's held open (env_windows.cpp),
    # and the map channel's event tag. The test defines Log() to read the event lines, so it compiles the files it needs instead of
    # linking nevr_core: the Env reads memory through the one reader (core/device_memory.cpp).
    set(_windows_map_fs_test_sources tests/windows_map_fs_test.cpp "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp" "${CMAKE_SOURCE_DIR}/src/core/device_memory.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/curl_transfer.cpp")

    add_executable(test_windows_map_fs ${_windows_map_fs_test_sources})

    set_target_properties(test_windows_map_fs PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_windows_map_fs PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_windows_map_fs PRIVATE GTest::gtest GTest::gtest_main CURL::libcurl ws2_32)

    gtest_discover_tests(test_windows_map_fs DISCOVERY_MODE PRE_TEST)
