# test_follow_record.cpp (#1413): the party-follow proceed run and the follow-decision tracker that the JoinPartyLobby
# and CanFollowParty hooks write from (patch/follow_record_rules.h). Header-only, pure.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows. src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_follow_record ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_follow_record.cpp)
target_include_directories(test_follow_record PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_follow_record PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_follow_record DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_follow_record)
