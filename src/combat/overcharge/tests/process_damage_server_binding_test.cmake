# test_process_damage_server_binding: the PC binding of ProcessDamageServer (process_damage_server_binding_test.cpp). A fragment of
# the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_process_damage_server_binding "${CMAKE_CURRENT_LIST_DIR}/process_damage_server_binding_test.cpp")
set_target_properties(test_process_damage_server_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_process_damage_server_binding PRIVATE -Werror)
# -Wno-unused-variable: the body's `uint64_t id` in the health-kill path (see src/runtime/combat/bindings/process_damage_server.cmake).
target_compile_options(test_process_damage_server_binding PRIVATE -Wno-unused-variable)
target_include_directories(test_process_damage_server_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_process_damage_server_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_process_damage_server_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_process_damage_server_binding)
