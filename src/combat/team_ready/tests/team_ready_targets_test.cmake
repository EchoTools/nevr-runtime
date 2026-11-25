# test_team_ready_targets: the pins of TEAM READY's script rows, compared with the module they replace (team_ready_targets_test.cpp;
# src/combat/team_ready/team_ready_targets.h). The test includes the old module's header for its constants and links nothing of it.
add_executable(test_team_ready_targets "${CMAKE_CURRENT_LIST_DIR}/team_ready_targets_test.cpp")
set_target_properties(test_team_ready_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_team_ready_targets PRIVATE -Werror)
target_include_directories(test_team_ready_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_team_ready_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_team_ready_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_team_ready_targets)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_team_ready_targets)
