# test_loc_script_rules: the pure rules of the translocator (loc_script_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_loc_script_rules "${CMAKE_CURRENT_LIST_DIR}/loc_script_rules_test.cpp")
set_target_properties(test_loc_script_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_loc_script_rules PRIVATE -Werror)
target_include_directories(test_loc_script_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_loc_script_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_loc_script_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_loc_script_rules)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_loc_script_rules)
