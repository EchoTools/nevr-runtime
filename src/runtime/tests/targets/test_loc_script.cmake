    # #2242 (H-LOC): the translocator's effect (runtime/combat/loc_script.h): the token, the counter and the guard, on a fake
    # detonator image that holds the pinned bytes. Links the drone's guard and spawn (drone_script.cpp), which it calls.
    add_executable(test_loc_script tests/test_loc_script.cpp combat/loc_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_loc_script.cpp combat/loc_script.cpp combat/drone_script.cpp hook/script_hooks.cpp hook/hook_guard.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_loc_script PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_loc_script PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_loc_script PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_loc_script DISCOVERY_MODE PRE_TEST)
