# test_heal_bubble_update_binding: the PC binding of CR15NetHealBubbleCS::Update (heal_bubble_update_binding_test.cpp). A fragment of
# the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The test includes the
# binding's source (src/runtime/combat/bindings/heal_bubble_update.cpp), which includes the body, so the target links no runtime library.
add_executable(test_heal_bubble_update_binding "${CMAKE_CURRENT_LIST_DIR}/heal_bubble_update_binding_test.cpp")
set_target_properties(test_heal_bubble_update_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_bubble_update_binding PRIVATE -Werror)
target_include_directories(test_heal_bubble_update_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_bubble_update_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_heal_bubble_update_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_bubble_update_binding)
