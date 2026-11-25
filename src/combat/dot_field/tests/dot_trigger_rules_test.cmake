# test_dot_trigger_rules: the DOT trigger script's decisions (dot_trigger_rules_test.cpp; src/combat/dot_field/dot_trigger_rules.h). A
# fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The
# header compiles no Windows header, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS).
add_executable(test_dot_trigger_rules "${CMAKE_CURRENT_LIST_DIR}/dot_trigger_rules_test.cpp")
set_target_properties(test_dot_trigger_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_dot_trigger_rules PRIVATE -Werror)
target_include_directories(test_dot_trigger_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_dot_trigger_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_dot_trigger_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_dot_trigger_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_dot_trigger_rules)
