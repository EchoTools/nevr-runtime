    # #1774 P13: the allow_incoming detour on CBroadcaster::Initialize, under MinHook on a 15-parameter stand-in.
    add_executable(test_broadcaster_allow_incoming tests/test_broadcaster_allow_incoming.cpp
      patch/broadcaster_allow_incoming.cpp log/boot_log_tee.cpp)

    set_source_files_properties(tests/test_broadcaster_allow_incoming.cpp patch/broadcaster_allow_incoming.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_broadcaster_allow_incoming PRIVATE NEVR_USE_MINHOOK)

    target_include_directories(test_broadcaster_allow_incoming PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_broadcaster_allow_incoming PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_broadcaster_allow_incoming DISCOVERY_MODE PRE_TEST)
