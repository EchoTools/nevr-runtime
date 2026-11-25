# test_deferred_disable_component_binding: the PC binding of Component_Disable (deferred_disable_component_binding_test.cpp). The test
# includes the binding's source (src/runtime/combat/bindings/deferred_disable_component.cpp), which includes the body, so no library carries
# it. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_deferred_disable_component_binding "${CMAKE_CURRENT_LIST_DIR}/deferred_disable_component_binding_test.cpp")
set_target_properties(test_deferred_disable_component_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_deferred_disable_component_binding PRIVATE -Werror)
target_include_directories(test_deferred_disable_component_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_deferred_disable_component_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_deferred_disable_component_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_deferred_disable_component_binding)
