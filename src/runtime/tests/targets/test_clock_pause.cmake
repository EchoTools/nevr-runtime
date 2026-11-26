    # #600: Combat's clocks and PAUSE (runtime/combat/clock_pause.h), 15 hooks on a fake game-mode script.
    add_executable(test_clock_pause tests/test_clock_pause.cpp combat/clock_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_clock_pause.cpp combat/clock_pause.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_clock_pause PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_clock_pause PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_clock_pause PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_clock_pause DISCOVERY_MODE PRE_TEST)
