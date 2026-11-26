    # #600: the RULES page's time rows in Combat (runtime/combat/capture_time.h), on a fake game-mode script.
    add_executable(test_capture_time tests/test_capture_time.cpp combat/capture_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_capture_time.cpp combat/capture_time.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_capture_time PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_capture_time PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_capture_time PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_capture_time DISCOVERY_MODE PRE_TEST)
