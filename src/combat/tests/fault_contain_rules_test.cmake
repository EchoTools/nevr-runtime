# test_fault_contain_rules: the combat fault containment's code list (fault_contain_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list
# `just test-auth-unit` runs names it; the host build builds the same source from this fragment.
add_executable(test_fault_contain_rules "${CMAKE_CURRENT_LIST_DIR}/fault_contain_rules_test.cpp")
set_target_properties(test_fault_contain_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_fault_contain_rules PRIVATE -Werror)
target_include_directories(test_fault_contain_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_fault_contain_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_fault_contain_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_fault_contain_rules)
