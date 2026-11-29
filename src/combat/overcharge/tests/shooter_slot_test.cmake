# test_shooter_slot: the shooter's damageable and the slot table read (shooter_slot.h, shooter_slot_test.cpp): every refusal of a slot,
# the shooter lookup, the boost through OverchargeRules, and the bonus it feeds. A fragment of the shape src/combat/CMakeLists.txt
# includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_shooter_slot "${CMAKE_CURRENT_LIST_DIR}/shooter_slot_test.cpp")
set_target_properties(test_shooter_slot PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_shooter_slot PRIVATE -Werror)
target_include_directories(test_shooter_slot PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_shooter_slot PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_shooter_slot DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_shooter_slot)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_shooter_slot)
