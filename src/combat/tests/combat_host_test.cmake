# test_combat_host: the combat core's port and its fake edge (combat_host_test.cpp). A fragment of the shape src/combat/CMakeLists.txt
# includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_combat_host "${CMAKE_CURRENT_LIST_DIR}/combat_host_test.cpp")
set_target_properties(test_combat_host PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_combat_host PRIVATE -Werror)
target_include_directories(test_combat_host PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_combat_host PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_combat_host DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_combat_host)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_combat_host)
