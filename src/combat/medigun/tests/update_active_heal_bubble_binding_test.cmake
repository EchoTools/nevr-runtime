# test_update_active_heal_bubble_binding: the PC binding of UpdateActiveHealBubble (update_active_heal_bubble_binding_test.cpp). A fragment of
# the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_update_active_heal_bubble_binding "${CMAKE_CURRENT_LIST_DIR}/update_active_heal_bubble_binding_test.cpp")
set_target_properties(test_update_active_heal_bubble_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_update_active_heal_bubble_binding PRIVATE -Werror)
target_include_directories(test_update_active_heal_bubble_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_update_active_heal_bubble_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_update_active_heal_bubble_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_update_active_heal_bubble_binding)
