# The scenario op mc_values: its parse and the scripted motion controller's rules (scenario/mc_device_rules.h, scenario_protocol.h).
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls Windows.
# Included by src/runtime/tests/native/CMakeLists.txt in the MinGW build and in the host build.
add_executable(test_scenario_mc_device ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_scenario_mc_device.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_scenario_mc_device.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_scenario_mc_device PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_scenario_mc_device PRIVATE nevr::plugin_sdk nlohmann_json::nlohmann_json GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_scenario_mc_device DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_scenario_mc_device)
