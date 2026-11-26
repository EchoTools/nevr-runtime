    # The host <-> runtime descriptor (core/runtime_abi.h): header-only validators that BugSplat64.dll
    # runs on nevr-runtime.dll's descriptor, and nevr-runtime.dll on the host's context.
    add_executable(test_runtime_abi tests/test_runtime_abi.cpp)

    set_source_files_properties(tests/test_runtime_abi.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_runtime_abi PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_runtime_abi PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_runtime_abi DISCOVERY_MODE PRE_TEST)
