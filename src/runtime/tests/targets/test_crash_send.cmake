    # Crash report send (core/crash_send.h, #1689): the reports a crash left in the crash folder go to nevr-api once,
    # from the BugSplat64.dll host and the Quest sentinel. Header only; the reports it reads come from the real writer
    # (core/crash_report.cpp), so the test links it.
    add_executable(test_crash_send
      tests/test_crash_send.cpp
      ${CMAKE_SOURCE_DIR}/src/core/crash_report.cpp)

    set_source_files_properties(tests/test_crash_send.cpp ${CMAKE_SOURCE_DIR}/src/core/crash_report.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_crash_send PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_compile_options(test_crash_send PRIVATE -Werror)

    target_link_libraries(test_crash_send PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_crash_send DISCOVERY_MODE PRE_TEST)
