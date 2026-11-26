    # #2242 (H-DOTT): the DOT FIELD remote trigger script's dispatch and next-node hooks (runtime/combat/dot_trigger.h),
    # on a fake copy of the detonator script.
    add_executable(test_dot_trigger tests/test_dot_trigger.cpp combat/dot_trigger.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_dot_trigger.cpp combat/dot_trigger.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_dot_trigger PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_dot_trigger PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_dot_trigger PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_dot_trigger DISCOVERY_MODE PRE_TEST)
