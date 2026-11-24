# #1423: AI bots on a dedicated server: the settings rewrite, the request, the schedule and the sites (server_bots.h).
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_server_bots ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_server_bots.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_server_bots.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_server_bots PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_server_bots PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk
  nlohmann_json::nlohmann_json)
gtest_discover_tests(test_server_bots DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_server_bots)
