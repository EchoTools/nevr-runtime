# test_team_ready_binding: the PC binding of TEAM READY's rows (team_ready_binding_test.cpp; src/runtime/combat/bindings/team_ready.cpp).
# The test includes the binding's source, so the binding is compiled into this target; no library carries it. A fragment of the
# shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_team_ready_binding "${CMAKE_CURRENT_LIST_DIR}/team_ready_binding_test.cpp")
set_target_properties(test_team_ready_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_team_ready_binding PRIVATE -Werror)
target_include_directories(test_team_ready_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_team_ready_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_team_ready_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_team_ready_binding)
