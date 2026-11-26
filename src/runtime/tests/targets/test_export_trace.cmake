    # #20: the export tracer. The thunk is assembly, so this test runs it (under Wine in test-auth-unit):
    # forwarded register, stack and float arguments, results, nesting, exceptions, threads.
    add_executable(test_export_trace
      tests/test_export_trace.cpp
      hook/export_trace_thunk.cpp
      hook/export_tracer.cpp)

    set_source_files_properties(tests/test_export_trace.cpp hook/export_trace_thunk.cpp hook/export_tracer.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_export_trace PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_export_trace PRIVATE GTest::gtest GTest::gtest_main)

    add_dependencies(test_export_trace nevr_export_trace_fixture)

    gtest_discover_tests(test_export_trace DISCOVERY_MODE PRE_TEST)
