    # #600: the script guards (runtime/combat/script_guard.h) through the script hook table, on a fake heal script.
    add_executable(test_script_guard tests/test_script_guard.cpp combat/script_guard.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)

    set_source_files_properties(tests/test_script_guard.cpp combat/script_guard.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_script_guard PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_script_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_script_guard PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_script_guard DISCOVERY_MODE PRE_TEST)
