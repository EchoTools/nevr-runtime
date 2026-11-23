# test_heal_bubble_update: the proven body of CR15NetHealBubbleCS::Update, run on fake objects (cr15_net_heal_bubble_cs_update_test.cpp, beside this file).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list
# `just test-auth-unit` runs names it. The test includes the body's source (src/combat/medigun/cr15_net_heal_bubble_cs_update.cpp), so the body's
# members that are only declared there are defined in its translation unit. No per-file compile option: the body compiles
# under this target's own flags (-Werror, the root's -Wall -Wextra), and a flag added for it would hide nothing it needs.
add_executable(test_heal_bubble_update "${CMAKE_CURRENT_LIST_DIR}/cr15_net_heal_bubble_cs_update_test.cpp")
set_target_properties(test_heal_bubble_update PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_bubble_update PRIVATE -Werror)
target_include_directories(test_heal_bubble_update PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_bubble_update PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_heal_bubble_update DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_bubble_update)
