    # docs/adr/0048 (the recipes): the PC's stock source over a synthetic install in a temp folder, through the shared half
    # (core/stock_source.cpp), the PC file seam's stamps (cdn/windows_map_fs.cpp) and the manifest folders installed_levels finds.
    set(_stock_source_test_sources tests/stock_source_test.cpp cargo/stock_source.cpp
      "${CMAKE_SOURCE_DIR}/src/cdn/windows_map_fs.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/env_windows.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/stock_source.cpp" server/installed_levels.cpp "${CMAKE_SOURCE_DIR}/src/cdn/curl_transfer.cpp")

    add_executable(test_stock_source ${_stock_source_test_sources})

    set_target_properties(test_stock_source PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_stock_source PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_stock_source PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk zstd::libzstd
      CURL::libcurl ws2_32)

    gtest_discover_tests(test_stock_source DISCOVERY_MODE PRE_TEST)
