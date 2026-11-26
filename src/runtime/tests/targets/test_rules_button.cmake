    # #600: the podium terminal's RULES button in Combat (runtime/combat/rules_button.h), on a fake podium script.
    add_executable(test_rules_button tests/test_rules_button.cpp combat/rules_button.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_rules_button.cpp combat/rules_button.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_rules_button PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_rules_button PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_rules_button PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_rules_button DISCOVERY_MODE PRE_TEST)
