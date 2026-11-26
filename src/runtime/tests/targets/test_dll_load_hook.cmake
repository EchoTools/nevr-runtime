    # DllLoadHook load-filter test (#361): the real LoadLibrary hooks under MinHook.
    add_executable(test_dll_load_hook tests/test_dll_load_hook.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp)

    set_source_files_properties(tests/test_dll_load_hook.cpp hook/dll_load_hook.cpp hook/hook_guard.cpp log/boot_log_tee.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_dll_load_hook PRIVATE NEVR_USE_MINHOOK NEVR_DLL_LOAD_HOOK_TESTING NEVR_TEST_HOOKS)

    target_include_directories(test_dll_load_hook PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_dll_load_hook PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    # #504's timing fixture loads the stand-in pnsrad.dll that test_export_trace builds.
    add_dependencies(test_dll_load_hook nevr_export_trace_fixture)

    gtest_discover_tests(test_dll_load_hook DISCOVERY_MODE PRE_TEST)
