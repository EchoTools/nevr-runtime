    # The server launcher's helpers (launcher/launcher_core.h, header-only): the argument quoting held to CommandLineToArgvW,
    # the logs folder listing and the run-log follower. main() stays in the launcher; this is the part that decides.
    add_executable(test_launcher_core tests/test_launcher_core.cpp)

    set_source_files_properties(tests/test_launcher_core.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_launcher_core PRIVATE -Werror)

    target_include_directories(test_launcher_core PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_launcher_core PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json shell32)

    gtest_discover_tests(test_launcher_core DISCOVERY_MODE PRE_TEST)
