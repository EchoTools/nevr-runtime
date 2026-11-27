    # The console sink's colour rule: escapes only when stderr is a terminal (log/console_color_rules.h, header-only).
    add_executable(test_console_color_rules tests/test_console_color_rules.cpp)
    set_target_properties(test_console_color_rules PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_compile_options(test_console_color_rules PRIVATE -Werror)

    target_include_directories(test_console_color_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_console_color_rules PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_console_color_rules DISCOVERY_MODE PRE_TEST)
