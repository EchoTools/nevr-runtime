# test_drone_hit_sphere_rules: the drone hit sphere's decisions (drone_hit_sphere_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_drone_hit_sphere_rules "${CMAKE_CURRENT_LIST_DIR}/drone_hit_sphere_rules_test.cpp")
set_target_properties(test_drone_hit_sphere_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_hit_sphere_rules PRIVATE -Werror)
target_include_directories(test_drone_hit_sphere_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_hit_sphere_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_hit_sphere_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_hit_sphere_rules)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_drone_hit_sphere_rules)
