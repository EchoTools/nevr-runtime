# test_announcer_callouts_rules: the decision half of the announcer callouts (announcer_callouts_rules_test.cpp;
# src/combat/announcer/announcer_callouts_rules.h). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS. The header compiles no Windows header, so the host build runs it too.
add_executable(test_announcer_callouts_rules "${CMAKE_CURRENT_LIST_DIR}/announcer_callouts_rules_test.cpp")
set_target_properties(test_announcer_callouts_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_announcer_callouts_rules PRIVATE -Werror)
target_include_directories(test_announcer_callouts_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_announcer_callouts_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_announcer_callouts_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_announcer_callouts_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_announcer_callouts_rules)
