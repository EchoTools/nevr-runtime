# test_process_damage_server: the reconstructed body of ProcessDamageServer, run on a fake component (process_damage_server_test.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_process_damage_server "${CMAKE_CURRENT_LIST_DIR}/process_damage_server_test.cpp")
set_target_properties(test_process_damage_server PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_process_damage_server PRIVATE -Werror)
target_include_directories(test_process_damage_server PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_process_damage_server PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_process_damage_server DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_process_damage_server)
# -Wno-unused-variable: the body (process_damage_server.cpp, the ACCEPT import, kept byte for byte) declares `uint64_t id = killerid->value;`
# in the health-kill path and never reads it. Under this target's -Wall that is an error, so this target alone is told not to report it.
target_compile_options(test_process_damage_server PRIVATE -Wno-unused-variable)
