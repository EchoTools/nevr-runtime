# #1401, docs/adr/0017 ("Join"): the join of a resolved code (patch/invite_join.h): header only, pure, a fake game seam.
# Class B in docs/audits/2026-11-23-native-unit-test-inventory.md: Windows appears only inside `#ifdef _WIN32` branches of
# headers that also build elsewhere, and the host build compiles their other branch.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_invite_join ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_invite_join.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_invite_join.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_invite_join PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_invite_join PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_invite_join DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_invite_join)
