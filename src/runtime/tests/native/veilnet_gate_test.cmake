# #2242 (EchoCombat 2.0.6): the destination recency, the send gate and the hello tries (combat/legacy_wire/send_gate_rules.h).
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_veilnet_gate ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_veilnet_gate.cpp)
target_include_directories(test_veilnet_gate PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_veilnet_gate PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_veilnet_gate DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_veilnet_gate)
