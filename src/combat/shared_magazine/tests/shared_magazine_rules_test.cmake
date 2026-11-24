# test_shared_magazine_rules: the decision half of the shared magazine's frisbee-disable skip (shared_magazine_rules_test.cpp;
# src/runtime/combat/shared_magazine_rules.h). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS. The header compiles no Windows header, so the host build runs it too.
add_executable(test_shared_magazine_rules "${CMAKE_CURRENT_LIST_DIR}/shared_magazine_rules_test.cpp")
set_target_properties(test_shared_magazine_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_shared_magazine_rules PRIVATE -Werror)
target_include_directories(test_shared_magazine_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_shared_magazine_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_shared_magazine_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_shared_magazine_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_shared_magazine_rules)
