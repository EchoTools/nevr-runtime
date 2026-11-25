# test_barrier_copies_rules: the barrier copies' decisions (barrier_copies_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_barrier_copies_rules "${CMAKE_CURRENT_LIST_DIR}/barrier_copies_rules_test.cpp")
set_target_properties(test_barrier_copies_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_barrier_copies_rules PRIVATE -Werror)
target_include_directories(test_barrier_copies_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_barrier_copies_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_barrier_copies_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_barrier_copies_rules)
