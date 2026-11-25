# test_pause_effects_binding: the PC binding of PAUSE's game-thread effects (pause_effects_binding_test.cpp; the binding is
# src/runtime/combat/bindings/pause_effects.cpp, included whole). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS. The binding calls the PC edge's types (nevr_combat) and the SDK's guarded reads, so the test links nevr_combat and
# defines Log() itself, as the edge's own test does; nlohmann-json is found because the announce header the rules header includes needs it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_pause_effects_binding "${CMAKE_CURRENT_LIST_DIR}/pause_effects_binding_test.cpp")
set_target_properties(test_pause_effects_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_pause_effects_binding PRIVATE -Werror)
target_include_directories(test_pause_effects_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_pause_effects_binding PRIVATE nevr_combat GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_pause_effects_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_pause_effects_binding)
