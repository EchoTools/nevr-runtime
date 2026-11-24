# #954 frame-time probe: the PURE half (frame/frame_stats.h: ring, window math, return-address predicate,
# ovrPerfStats extraction, log lines). The hook and the log call (frame_stats.cpp) are not linked here.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows. src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_frame_stats ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_frame_stats.cpp)
target_include_directories(test_frame_stats PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_frame_stats PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_frame_stats DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_frame_stats)
