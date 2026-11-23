# test_process_damage_server_targets: the PC address and row layout of ProcessDamageServer (process_damage_server_targets_test.cpp). A fragment of
# the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_process_damage_server_targets "${CMAKE_CURRENT_LIST_DIR}/process_damage_server_targets_test.cpp")
set_target_properties(test_process_damage_server_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_process_damage_server_targets PRIVATE -Werror)
target_include_directories(test_process_damage_server_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_process_damage_server_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_process_damage_server_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_process_damage_server_targets)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_process_damage_server_targets)
