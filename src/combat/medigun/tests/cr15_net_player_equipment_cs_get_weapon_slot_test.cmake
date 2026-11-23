# test_get_weapon_slot: the GetWeaponSlot reconstruction (src/reconstruction/r15), run on a byte buffer laid out at the body's offsets.
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_get_weapon_slot "${CMAKE_CURRENT_LIST_DIR}/cr15_net_player_equipment_cs_get_weapon_slot_test.cpp")
set_target_properties(test_get_weapon_slot PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_get_weapon_slot PRIVATE -Werror)
target_include_directories(test_get_weapon_slot PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_get_weapon_slot PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_get_weapon_slot DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_get_weapon_slot)
