# test_match_control_messages: the match-control messages' sender and listeners on the fake edge (match_control_messages_test.cpp;
# docs/adr/0050-combat-message-schema.md sections 3 to 5, 7 and 8; docs/quest/combat/match_control_messages.md). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit`
# runs names it. The bodies are read back with nlohmann-json.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_match_control_messages "${CMAKE_CURRENT_LIST_DIR}/match_control_messages_test.cpp")
set_target_properties(test_match_control_messages PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_match_control_messages PRIVATE -Werror)
target_include_directories(test_match_control_messages PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_match_control_messages PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_match_control_messages DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_match_control_messages)
