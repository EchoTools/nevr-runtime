# test_get_weapon_slot: the GetWeaponSlot body (src/combat/medigun/cr15_net_player_equipment_cs_get_weapon_slot.cpp, the proven copy of
# nevr-giveyouup at bcbdc31298, grade ACCEPT), run on a byte buffer laid out at the body's offsets.
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
# The body quotes "pipeline_prelude.h", which lives in src/combat/, so that directory is on this target's include path as well.
add_executable(test_get_weapon_slot "${CMAKE_CURRENT_LIST_DIR}/cr15_net_player_equipment_cs_get_weapon_slot_test.cpp")
set_target_properties(test_get_weapon_slot PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_get_weapon_slot PRIVATE -Werror)
target_include_directories(test_get_weapon_slot PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/combat")
target_link_libraries(test_get_weapon_slot PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_get_weapon_slot DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_get_weapon_slot)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_get_weapon_slot)
