    # #593: Log() routes by boot phase. Links the real Log() (nevr_core) and the real boot tee.
    add_executable(test_boot_log_routing tests/test_boot_log_routing.cpp log/boot_log_tee.cpp)

    set_source_files_properties(tests/test_boot_log_routing.cpp log/boot_log_tee.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_boot_log_routing PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_boot_log_routing PRIVATE GTest::gtest GTest::gtest_main nevr_core)

    gtest_discover_tests(test_boot_log_routing DISCOVERY_MODE PRE_TEST)
