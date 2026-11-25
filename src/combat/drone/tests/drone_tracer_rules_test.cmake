# test_drone_tracer_rules: the drone tracer filter's decision (drone_tracer_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_drone_tracer_rules "${CMAKE_CURRENT_LIST_DIR}/drone_tracer_rules_test.cpp")
set_target_properties(test_drone_tracer_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_tracer_rules PRIVATE -Werror)
target_include_directories(test_drone_tracer_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_tracer_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_tracer_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_tracer_rules)
