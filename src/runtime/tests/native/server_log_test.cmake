# #1246: the server launcher's run-log selection and console line (launcher/server_log.h, header-only) and the run ID format
# it shares with the runtime (core/run_id.h). The launcher's own window is not driven here: this is the pure part.
# Class B in docs/audits/2026-11-23-native-unit-test-inventory.md: Windows appears only inside `#ifdef _WIN32` branches of
# headers that also build elsewhere, and the host build compiles their other branch.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_server_log ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_server_log.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_server_log.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_server_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_server_log PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_server_log DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_server_log)
