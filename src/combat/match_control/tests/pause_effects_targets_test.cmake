# test_pause_effects_targets: the PC addresses and layouts of PAUSE's effects (pause_effects_targets_test.cpp; docs/quest/combat/pause_effects.md). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_pause_effects_targets "${CMAKE_CURRENT_LIST_DIR}/pause_effects_targets_test.cpp")
set_target_properties(test_pause_effects_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_pause_effects_targets PRIVATE -Werror)
target_include_directories(test_pause_effects_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_pause_effects_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_pause_effects_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_pause_effects_targets)
