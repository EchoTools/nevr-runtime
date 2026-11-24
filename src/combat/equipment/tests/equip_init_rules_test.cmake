# test_equip_init_rules: the EquipInit observer's pins and decisions (equip_init_rules_test.cpp, rules in
# combat/equipment/equip_init_rules.h). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it. It compiles no Windows header, so the
# host build (the NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt) builds it too.
add_executable(test_equip_init_rules "${CMAKE_CURRENT_LIST_DIR}/equip_init_rules_test.cpp")
set_target_properties(test_equip_init_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_equip_init_rules PRIVATE -Werror)
target_include_directories(test_equip_init_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_equip_init_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_equip_init_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_equip_init_rules)
# The host build's list of what it builds and runs (NEVR_NATIVE_UNIT_TESTS; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_equip_init_rules)
