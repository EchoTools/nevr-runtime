    # S56b: the one detour on echovr.exe's ovr_GetInputState wrapper (patch/input_filter_hook.h) under MinHook, against a fake
    # game image holding the wrapper's real 55 bytes at their real RVA, and the slot it jumps through.
    add_executable(test_input_filter_hook tests/test_input_filter_hook.cpp patch/input_filter_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp)

    set_source_files_properties(tests/test_input_filter_hook.cpp patch/input_filter_hook.cpp hook/hook_guard.cpp
      log/boot_log_tee.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_input_filter_hook PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_input_filter_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_input_filter_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_input_filter_hook DISCOVERY_MODE PRE_TEST)
