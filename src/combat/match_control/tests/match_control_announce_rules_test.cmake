# test_match_control_announce_rules: the `rules` and `map_switch` bodies of ADR 0050 (match_control_announce_rules_test.cpp). A fragment of the
# shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just
# test-auth-unit` runs names it. nlohmann-json is found here because this directory's scope does not inherit the runtime's find.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_match_control_announce_rules "${CMAKE_CURRENT_LIST_DIR}/match_control_announce_rules_test.cpp")
set_target_properties(test_match_control_announce_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_match_control_announce_rules PRIVATE -Werror)
target_include_directories(test_match_control_announce_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_match_control_announce_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_match_control_announce_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_match_control_announce_rules)
