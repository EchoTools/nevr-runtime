# #1845: the log level of a relative \\?\ path the CreateDirectoryW hook creates (platform-compat's nt_path_log.h): header only, pure.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_nt_path_log ${CMAKE_SOURCE_DIR}/src/runtime/tests/nt_path_log_test.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/nt_path_log_test.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_nt_path_log PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_nt_path_log PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_nt_path_log DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_nt_path_log)
