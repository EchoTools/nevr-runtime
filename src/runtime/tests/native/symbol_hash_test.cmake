# CSymbol64Hash with plain `char` unsigned, as under the NDK's AArch64 clang (#657). A change to
# nevr/symbol_hash.h that zero-extends a byte >= 0x80 passes with the default signed char and fails here.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_symbol_hash ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_symbol_hash.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_symbol_hash.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_symbol_hash PRIVATE -funsigned-char)
target_include_directories(test_symbol_hash PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_symbol_hash PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_symbol_hash DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_symbol_hash)
