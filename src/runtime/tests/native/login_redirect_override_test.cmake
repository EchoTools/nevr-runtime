# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_login_redirect_override
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_login_redirect_override.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/lifecycle/login_redirect_override.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_login_redirect_override.cpp ${CMAKE_SOURCE_DIR}/src/runtime/lifecycle/login_redirect_override.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_login_redirect_override PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_login_redirect_override PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_login_redirect_override DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_login_redirect_override)
