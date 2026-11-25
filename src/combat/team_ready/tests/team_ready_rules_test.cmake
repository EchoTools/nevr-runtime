# test_team_ready_rules: the decisions of TEAM READY (team_ready_rules_test.cpp; src/combat/team_ready/team_ready_rules.h). A fragment of
# the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The header compiles
# no Windows header, so the host build runs it too.
add_executable(test_team_ready_rules "${CMAKE_CURRENT_LIST_DIR}/team_ready_rules_test.cpp")
set_target_properties(test_team_ready_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_team_ready_rules PRIVATE -Werror)
target_include_directories(test_team_ready_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_team_ready_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_team_ready_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_team_ready_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_team_ready_rules)
