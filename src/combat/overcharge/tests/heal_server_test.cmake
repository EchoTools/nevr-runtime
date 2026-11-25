# test_heal_server: the PC body of the health-then-armour heal, HealServer's reconstruction (heal_server_test.cpp). The test includes
# the body's source (src/combat/overcharge/heal_server.cpp), so the body is compiled into this target; no library carries it. A
# fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_heal_server "${CMAKE_CURRENT_LIST_DIR}/heal_server_test.cpp")
set_target_properties(test_heal_server PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_server PRIVATE -Werror)
target_include_directories(test_heal_server PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_server PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_heal_server DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_server)
