# test_combat_host_windows: the PC edge of the combat core's port against a fake plugin context (combat_host_windows_test.cpp). A
# fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
# The test defines Log() itself, as the runtime's tests do, and reads the lines the edge wrote.
add_executable(test_combat_host_windows "${CMAKE_CURRENT_LIST_DIR}/combat_host_windows_test.cpp")
set_target_properties(test_combat_host_windows PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_combat_host_windows PRIVATE -Werror)
target_include_directories(test_combat_host_windows PRIVATE "${CMAKE_SOURCE_DIR}/src")
# nlohmann_json and nevr_api: runtime/compat/peer_message_rules.h, which the capacity tie reads, includes both.
target_link_libraries(test_combat_host_windows PRIVATE nevr_combat GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json nevr_api)
gtest_discover_tests(test_combat_host_windows DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_combat_host_windows)
