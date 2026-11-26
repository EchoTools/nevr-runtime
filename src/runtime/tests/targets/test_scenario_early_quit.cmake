    # test_scenario_ui_text.cpp (#906, the ui_text fire action in runtime/scenario/scenario_protocol.h) and test_scenario_invite.cpp
    # (#1156, the invite fire actions) ride in this executable.
    add_executable(test_scenario_early_quit tests/test_scenario_early_quit.cpp tests/test_scenario_ui_text.cpp tests/test_scenario_invite.cpp)

    set_source_files_properties(tests/test_scenario_early_quit.cpp tests/test_scenario_ui_text.cpp tests/test_scenario_invite.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_scenario_early_quit PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_scenario_early_quit PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_scenario_early_quit DISCOVERY_MODE PRE_TEST)
