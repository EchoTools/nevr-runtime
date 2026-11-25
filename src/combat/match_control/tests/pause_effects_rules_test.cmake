# test_pause_effects_rules: the decisions of PAUSE's game-thread effects (pause_effects_rules_test.cpp; docs/quest/combat/pause_effects.md). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
# nlohmann-json is found here because the announce header the rules header includes needs it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_pause_effects_rules "${CMAKE_CURRENT_LIST_DIR}/pause_effects_rules_test.cpp")
set_target_properties(test_pause_effects_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_pause_effects_rules PRIVATE -Werror)
target_include_directories(test_pause_effects_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_pause_effects_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_pause_effects_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_pause_effects_rules)
