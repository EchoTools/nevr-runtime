# Which game socket a server reply goes back to (compat/route_table.h): header only, pure; it links the codec
# (compat/evr_codec.cpp) that parses and builds the frames.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows. src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_route_table
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_route_table.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_route_table.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_route_table PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_route_table PRIVATE nevr::plugin_sdk
  GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_route_table DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_route_table)
