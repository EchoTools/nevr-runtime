    # #2242 (H-BARR): the barrier copies' value sites through the script hook table (runtime/combat/barrier_copies.h),
    # on a fake copy image holding the stock bytes at each site.
    add_executable(test_barrier_copies tests/test_barrier_copies.cpp combat/barrier_copies.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_barrier_copies.cpp combat/barrier_copies.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_barrier_copies PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_barrier_copies PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_barrier_copies PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_barrier_copies DISCOVERY_MODE PRE_TEST)
