# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_xpid_patch ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_xpid_patch.cpp)
target_include_directories(test_xpid_patch PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(test_xpid_patch PRIVATE GTest::gtest GTest::gtest_main)
# DISCOVERY_MODE PRE_TEST: defer test discovery to ctest-invocation time instead
# of running the cross-compiled .exe as a POST_BUILD step. The default POST_BUILD
# discovery executes the Windows binary on the Linux build host under Wine with a
# 5s timeout, which the Wine cold-start exceeds — failing the build even though the
# tests themselves pass. PRE_TEST keeps `cmake --build` from launching Wine.
gtest_discover_tests(test_xpid_patch DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_xpid_patch)
