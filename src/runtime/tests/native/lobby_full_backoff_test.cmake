# test_lobby_full_backoff.cpp (#1011, header-only patch/lobby_full_backoff_rules.h): the lobby-full retry policy.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_lobby_full_backoff ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_lobby_full_backoff.cpp)
target_include_directories(test_lobby_full_backoff PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_lobby_full_backoff PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_lobby_full_backoff DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_lobby_full_backoff)
