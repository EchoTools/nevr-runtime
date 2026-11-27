    # test_scenario_ui_text.cpp (#906, the ui_text fire action in runtime/scenario/scenario_protocol.h) and test_scenario_invite.cpp
    # (#1156, the invite fire actions) ride in this executable.
    # test_scenario_select_tac_mod.cpp (the select_tac_mod op's parse) and test_tac_mod_select_rules.cpp (its rules, with
    # scenario/tac_mod_select_rules.cpp) ride in it too (#2875, brief 20 B1 harness).
    # test_scenario_pass_mark.cpp (the pass_mark op's parse and its line, #2875 B1 harness) rides in this executable.
    add_executable(test_scenario_early_quit tests/test_scenario_early_quit.cpp tests/test_scenario_ui_text.cpp tests/test_scenario_invite.cpp
      tests/test_scenario_select_tac_mod.cpp tests/test_tac_mod_select_rules.cpp scenario/tac_mod_select_rules.cpp
      tests/test_scenario_pass_mark.cpp)
    set_target_properties(test_scenario_early_quit PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_scenario_early_quit PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_scenario_early_quit PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_scenario_early_quit DISCOVERY_MODE PRE_TEST)
