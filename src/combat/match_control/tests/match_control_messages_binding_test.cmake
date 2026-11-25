# test_match_control_messages_binding: the PC binding of the match-control messages (match_control_messages_binding_test.cpp; the binding is
# src/runtime/combat/bindings/match_control_messages.cpp, included whole). A fragment of the shape src/combat/CMakeLists.txt includes:
# it defines its target and appends the name to NEVR_COMBAT_TESTS. The binding calls the PC edge (nevr_combat), so the test links it and
# defines Log() itself, as the edge's own test does; nevr_api and nlohmann-json: runtime/compat/peer_dispatch_rules.h, which the rate tie
# reads, includes both.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_match_control_messages_binding "${CMAKE_CURRENT_LIST_DIR}/match_control_messages_binding_test.cpp")
set_target_properties(test_match_control_messages_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_match_control_messages_binding PRIVATE -Werror)
target_include_directories(test_match_control_messages_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_match_control_messages_binding PRIVATE nevr_combat GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json nevr_api)
gtest_discover_tests(test_match_control_messages_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_match_control_messages_binding)
