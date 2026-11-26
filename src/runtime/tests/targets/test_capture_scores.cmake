    # #600: the RULES page's starting scores on the capture points (runtime/combat/capture_scores.h), on two fake scripts.
    add_executable(test_capture_scores tests/test_capture_scores.cpp combat/capture_scores.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_capture_scores.cpp combat/capture_scores.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_capture_scores PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_capture_scores PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_capture_scores PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_capture_scores DISCOVERY_MODE PRE_TEST)
