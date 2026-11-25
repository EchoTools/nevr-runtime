# test_wall_script_nodes_binding: the PC binding of the UMBRAL VEIL wall's two node bodies (wall_script_nodes_binding_test.cpp). The
# test includes the binding's source and compiles the script table it checks (hook/script_hooks.cpp, hook/hook_guard.cpp). A
# fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_wall_script_nodes_binding "${CMAKE_CURRENT_LIST_DIR}/wall_script_nodes_binding_test.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/hook/script_hooks.cpp" "${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp")
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/runtime/hook/script_hooks.cpp" "${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp"
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_target_properties(test_wall_script_nodes_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_definitions(test_wall_script_nodes_binding PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
target_compile_options(test_wall_script_nodes_binding PRIVATE -Werror)
target_include_directories(test_wall_script_nodes_binding PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/combat")
target_link_libraries(test_wall_script_nodes_binding PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
gtest_discover_tests(test_wall_script_nodes_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_wall_script_nodes_binding)
