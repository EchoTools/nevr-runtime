    # #2242: the announcer callouts (runtime/combat/announcer_callouts.h), on a fake announcer script.
    add_executable(test_announcer_callouts tests/test_announcer_callouts.cpp combat/announcer_callouts.cpp hook/script_hooks.cpp hook/hook_guard.cpp "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp")

    set_source_files_properties(tests/test_announcer_callouts.cpp combat/announcer_callouts.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_announcer_callouts PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_announcer_callouts PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_announcer_callouts PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_announcer_callouts DISCOVERY_MODE PRE_TEST)
