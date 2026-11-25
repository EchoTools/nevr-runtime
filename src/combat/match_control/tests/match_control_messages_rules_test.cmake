# test_match_control_messages_rules: who a role takes a match-control message from, the podium's PAUSE ask, the rate and the record bound
# (match_control_messages_rules_test.cpp; docs/adr/0050-combat-message-schema.md sections 3, 4, 7 and 8). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit`
# runs names it. nlohmann-json is found here because the codec headers the rules header includes use it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_match_control_messages_rules "${CMAKE_CURRENT_LIST_DIR}/match_control_messages_rules_test.cpp")
set_target_properties(test_match_control_messages_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_match_control_messages_rules PRIVATE -Werror)
target_include_directories(test_match_control_messages_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_match_control_messages_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_match_control_messages_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_match_control_messages_rules)
