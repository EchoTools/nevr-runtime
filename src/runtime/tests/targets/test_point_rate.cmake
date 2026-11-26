    # #600: POINT RATE and PAUSE on the capture points (runtime/combat/point_rate.h), on a fake capture point script.
    add_executable(test_point_rate tests/test_point_rate.cpp combat/point_rate.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_point_rate.cpp combat/point_rate.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_point_rate PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_point_rate PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_point_rate PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_point_rate DISCOVERY_MODE PRE_TEST)
