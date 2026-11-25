# test_drone_death_fx_rules: the drone death explosion's queue outcome, released-context check and replay order (drone_death_fx_rules_test.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list
# `just test-auth-unit` runs names it. The rule includes the shared dronekill rules header, which is header only: no library to link.
add_executable(test_drone_death_fx_rules "${CMAKE_CURRENT_LIST_DIR}/drone_death_fx_rules_test.cpp")
set_target_properties(test_drone_death_fx_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_death_fx_rules PRIVATE -Werror)
target_include_directories(test_drone_death_fx_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_death_fx_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_death_fx_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_death_fx_rules)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_drone_death_fx_rules)
