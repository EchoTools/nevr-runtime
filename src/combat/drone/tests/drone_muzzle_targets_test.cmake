# test_drone_muzzle_targets: the drone muzzle spawn's PC addresses and bytes (drone_muzzle_targets_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_drone_muzzle_targets "${CMAKE_CURRENT_LIST_DIR}/drone_muzzle_targets_test.cpp")
set_target_properties(test_drone_muzzle_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_muzzle_targets PRIVATE -Werror)
target_include_directories(test_drone_muzzle_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_muzzle_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_muzzle_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_muzzle_targets)
