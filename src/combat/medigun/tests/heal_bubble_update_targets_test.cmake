# test_heal_bubble_update_targets: the MEDIGUN heal bubble Update's game address and call shape, held to the bytes they were read from
# (heal_bubble_update_targets_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_heal_bubble_update_targets "${CMAKE_CURRENT_LIST_DIR}/heal_bubble_update_targets_test.cpp")
set_target_properties(test_heal_bubble_update_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_bubble_update_targets PRIVATE -Werror)
target_include_directories(test_heal_bubble_update_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_bubble_update_targets PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_heal_bubble_update_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_bubble_update_targets)
