    # #600: the capture point's unlock time and its countdown under PAUSE (runtime/combat/unlock_time.h).
    add_executable(test_unlock_time tests/test_unlock_time.cpp combat/unlock_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_unlock_time.cpp combat/unlock_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_unlock_time PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_unlock_time PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_unlock_time PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_unlock_time DISCOVERY_MODE PRE_TEST)
