# #2110: the yield phase of CSpinWait::WaitForValue (patch/spin_wait_rules.h). Plain checks, no gtest.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_spin_wait_rules ${CMAKE_SOURCE_DIR}/src/runtime/tests/spin_wait_rules_test.cpp)
target_include_directories(test_spin_wait_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME test_spin_wait_rules COMMAND test_spin_wait_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_spin_wait_rules)
