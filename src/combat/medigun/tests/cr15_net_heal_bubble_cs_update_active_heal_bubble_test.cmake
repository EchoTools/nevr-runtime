# test_heal_bubble_active_update: the REVIEW-grade body of CR15NetHealBubbleCS::UpdateActiveHealBubble
# (cr15_net_heal_bubble_cs_update_active_heal_bubble_test.cpp, beside this file; the body is src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the
# list `just test-auth-unit` runs names it. The test includes the body's source, so the body is compiled into this target only.
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
add_executable(test_heal_bubble_active_update "${CMAKE_CURRENT_LIST_DIR}/cr15_net_heal_bubble_cs_update_active_heal_bubble_test.cpp")
set_target_properties(test_heal_bubble_active_update PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_bubble_active_update PRIVATE -Werror)
target_include_directories(test_heal_bubble_active_update PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_bubble_active_update PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_heal_bubble_active_update DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_bubble_active_update)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_heal_bubble_active_update)
