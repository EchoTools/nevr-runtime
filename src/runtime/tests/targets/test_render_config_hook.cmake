    # #1139: the two observer hooks and Poll under MinHook, against a fake image with the real prologues at their RVAs.
    add_executable(test_render_config_hook tests/test_render_config_hook.cpp patch/render_config.cpp
      patch/render_config_hook.cpp patch/gpu_score.cpp hook/hook_guard.cpp log/runtime_adapter_note.cpp)

    set_source_files_properties(tests/test_render_config_hook.cpp patch/render_config.cpp
      patch/render_config_hook.cpp patch/gpu_score.cpp hook/hook_guard.cpp log/runtime_adapter_note.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_render_config_hook PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS
      NEVR_RENDER_CONFIG_TESTING)

    target_include_directories(test_render_config_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_render_config_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_render_config_hook DISCOVERY_MODE PRE_TEST)
