    # #600: the DOT FIELD script's sound and scene-set hooks (runtime/combat/dot_script.h), on a fake DOT script.
    add_executable(test_dot_script tests/test_dot_script.cpp combat/dot_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_dot_script.cpp combat/dot_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_dot_script PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_dot_script PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_dot_script PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_dot_script DISCOVERY_MODE PRE_TEST)
