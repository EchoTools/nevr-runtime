    # #600: the shared magazine script fix's PC binding (combat/bindings/shared_magazine.cpp), on a fake shared magazine script.
    add_executable(test_shared_magazine tests/test_shared_magazine.cpp combat/bindings/shared_magazine.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)
    set_target_properties(test_shared_magazine PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_compile_definitions(test_shared_magazine PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_shared_magazine PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_shared_magazine PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_shared_magazine DISCOVERY_MODE PRE_TEST)
