# test_load_and_apply_item: the proven body of CR15NetCustomizationCS::LoadAndApplyItem, run on fake objects
# (cr15_net_customization_cs_load_and_apply_item_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it
# defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_load_and_apply_item "${CMAKE_CURRENT_LIST_DIR}/cr15_net_customization_cs_load_and_apply_item_test.cpp")
set_target_properties(test_load_and_apply_item PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_load_and_apply_item PRIVATE -Werror)
# The body is included below and spells the memory-context assert as __builtin_debugtrap(); mingw GCC has no such builtin, so
# it maps to __builtin_trap(), the mapping the reconstruction tree used for this assert before 8fcef8293 removed it (the sibling bodies
# there call __builtin_trap for the same assert). The definition is on this target only: the body is compiled nowhere else (no library object), so no other source sees it.
target_compile_options(test_load_and_apply_item PRIVATE "-D__builtin_debugtrap=__builtin_trap")
target_include_directories(test_load_and_apply_item PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_load_and_apply_item PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_load_and_apply_item DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_load_and_apply_item)
