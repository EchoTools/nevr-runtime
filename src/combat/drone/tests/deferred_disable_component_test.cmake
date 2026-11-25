# test_deferred_disable_component: the PC body of Component_Disable (deferred_disable_component_test.cpp).
# The test includes the body's source (src/combat/drone/deferred_disable_component.cpp), so the body is compiled into this target;
# no library carries it. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to
# NEVR_COMBAT_TESTS.
add_executable(test_deferred_disable_component "${CMAKE_CURRENT_LIST_DIR}/deferred_disable_component_test.cpp")
set_target_properties(test_deferred_disable_component PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_deferred_disable_component PRIVATE -Werror)
target_include_directories(test_deferred_disable_component PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_deferred_disable_component PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_deferred_disable_component DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_deferred_disable_component)
