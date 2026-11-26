    # The stub LibOVRPlatform64_1.dll (src/libovr-stub): loaded under Wine, its export table held to exports.def (copied beside the test)
    # and the answers pnsovr.dll branches on.
    add_executable(test_libovr_stub tests/test_libovr_stub.cpp)

    set_source_files_properties(tests/test_libovr_stub.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_libovr_stub PRIVATE -Werror)

    target_link_libraries(test_libovr_stub PRIVATE GTest::gtest GTest::gtest_main)

    add_dependencies(test_libovr_stub LibOVRPlatform64_1)

    add_custom_command(TARGET test_libovr_stub POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/src/libovr-stub/exports.def
        $<TARGET_FILE_DIR:test_libovr_stub>/libovr_stub_exports.def)

    gtest_discover_tests(test_libovr_stub DISCOVERY_MODE PRE_TEST WORKING_DIRECTORY $<TARGET_FILE_DIR:test_libovr_stub>)
