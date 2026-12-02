# ADR 0034 H2: AttachRecorded records a hook the attach took. The test includes only runtime/hook/hook_guard.h, which
# names no Windows header, so it is a class A target (docs/audits/2026-11-23-native-unit-test-inventory.md). The MinGW build
# (src/runtime/CMakeLists.txt, run under Wine by `just test-auth-unit`) and the host build (`just test-native-unit`) both include this fragment.
add_executable(test_attach_recorded ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_attach_recorded.cpp)
target_include_directories(test_attach_recorded PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_attach_recorded PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_attach_recorded DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_attach_recorded)
