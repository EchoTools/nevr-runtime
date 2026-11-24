# test_heal_bubble_activate_locally: the proven body of CR15NetHealBubbleCS::ActivateHealBubbleLocally, run on fake objects
# (cr15_net_heal_bubble_cs_activate_heal_bubble_locally_test.cpp, beside this file). A fragment of the shape src/combat/CMakeLists.txt
# includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it. The
# test includes the body's source (src/combat/medigun/cr15_net_heal_bubble_cs_activate_heal_bubble_locally.cpp), so the body's
# members that are only declared there are defined in its translation unit. No per-file compile option: the body compiles under
# this target's own flags (-Werror, the root's -Wall -Wextra), and a flag added for it would hide nothing it needs.
add_executable(test_heal_bubble_activate_locally "${CMAKE_CURRENT_LIST_DIR}/cr15_net_heal_bubble_cs_activate_heal_bubble_locally_test.cpp")
set_target_properties(test_heal_bubble_activate_locally PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_bubble_activate_locally PRIVATE -Werror)
target_include_directories(test_heal_bubble_activate_locally PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_bubble_activate_locally PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_heal_bubble_activate_locally DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_bubble_activate_locally)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_heal_bubble_activate_locally)
