    # The PC half of the published plugin SDK (sdk/include/nevr/pc/: safe_memory.h, hook_manager.h, nevr_common.h), on pages and
    # files the test makes, under real MinHook. No game image.
    add_executable(test_sdk_pc_headers tests/test_sdk_pc_headers.cpp)

    set_source_files_properties(tests/test_sdk_pc_headers.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_sdk_pc_headers PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_sdk_pc_headers PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main minhook)

    gtest_discover_tests(test_sdk_pc_headers DISCOVERY_MODE PRE_TEST)
