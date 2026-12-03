# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows (the rules are header-only C++). The fragment shape is the one every file in this directory uses (CMakeLists.txt
# here explains the two configures).
add_executable(test_lobby_join_rules ${CMAKE_SOURCE_DIR}/src/runtime/tests/lobby_join_rules_test.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/lobby_join_rules_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_lobby_join_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_lobby_join_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_lobby_join_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_lobby_join_rules)
