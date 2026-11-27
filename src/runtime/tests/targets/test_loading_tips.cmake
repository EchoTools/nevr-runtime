    # #1774: the loading-tip node hooks, installed into a hand-assembled image under real MinHook (no game binary).
    add_executable(test_loading_tips tests/test_loading_tips.cpp patch/loading_tips.cpp hook/hook_guard.cpp
      hook/hook_liveness.cpp log/boot_log_tee.cpp)
    set_target_properties(test_loading_tips PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_compile_definitions(test_loading_tips PRIVATE NEVR_USE_MINHOOK)

    target_include_directories(test_loading_tips PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_loading_tips PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_loading_tips DISCOVERY_MODE PRE_TEST)
