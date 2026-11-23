# test_load_and_apply_item_targets: the PC address, extent, prologue and call sites of CR15NetCustomizationCS::LoadAndApplyItem
# (load_and_apply_item_targets_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS.
add_executable(test_load_and_apply_item_targets "${CMAKE_CURRENT_LIST_DIR}/load_and_apply_item_targets_test.cpp")
set_target_properties(test_load_and_apply_item_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_load_and_apply_item_targets PRIVATE -Werror)
target_include_directories(test_load_and_apply_item_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_load_and_apply_item_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_load_and_apply_item_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_load_and_apply_item_targets)
