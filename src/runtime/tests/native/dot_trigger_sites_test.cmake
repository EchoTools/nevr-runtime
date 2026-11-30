# The DOT trigger script's eight stock-byte pins (combat/dot_field/dot_trigger_targets.h), checked against the stock detonator's bytes.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: the test includes only the header, which compiles no Windows
# header and calls no Windows function.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_dot_trigger_sites ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_dot_trigger_sites.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_dot_trigger_sites.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_dot_trigger_sites PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_dot_trigger_sites PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_dot_trigger_sites DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_dot_trigger_sites)
