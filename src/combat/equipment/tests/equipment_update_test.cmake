# test_equipment_update: the equipment-update body decode and the handle test (equipment_update_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_equipment_update "${CMAKE_CURRENT_LIST_DIR}/equipment_update_test.cpp")
set_target_properties(test_equipment_update PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_equipment_update PRIVATE -Werror)
target_include_directories(test_equipment_update PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_equipment_update PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_equipment_update DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_equipment_update)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_equipment_update)
