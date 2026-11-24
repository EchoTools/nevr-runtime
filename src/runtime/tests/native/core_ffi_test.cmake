# core/update/core_ffi.cpp with the install core's C ABI replaced by recording fakes (the Rust core is not linked here):
# which entry point each wrapper calls, the error text it reports, and what it frees and closes.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_core_ffi ${CMAKE_SOURCE_DIR}/src/runtime/tests/core_ffi_test.cpp ${CMAKE_SOURCE_DIR}/src/runtime/../core/update/core_ffi.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/core_ffi_test.cpp ${CMAKE_SOURCE_DIR}/src/runtime/../core/update/core_ffi.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_core_ffi PRIVATE -Werror)
target_compile_definitions(test_core_ffi PRIVATE NEVR_UPDATE_CORE_LINKED=1)
target_include_directories(test_core_ffi PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR})
target_link_libraries(test_core_ffi PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_core_ffi DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_core_ffi)
