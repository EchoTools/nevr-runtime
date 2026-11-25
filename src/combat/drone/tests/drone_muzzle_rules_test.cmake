# test_drone_muzzle_rules: the drone shot's gate before the FireBulletLocal body (drone_muzzle_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_drone_muzzle_rules "${CMAKE_CURRENT_LIST_DIR}/drone_muzzle_rules_test.cpp")
set_target_properties(test_drone_muzzle_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_muzzle_rules PRIVATE -Werror)
target_include_directories(test_drone_muzzle_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_muzzle_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_muzzle_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_muzzle_rules)
