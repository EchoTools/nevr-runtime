# Class B in docs/audits/2026-11-23-native-unit-test-inventory.md: Windows appears only inside `#ifdef _WIN32` branches of
# headers that also build elsewhere, and the host build compiles their other branch.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_callback_unregistration
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_callback_unregistration.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_main_thread_handoff.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/server/callback_unregistration.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/server/main_thread_handoff.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/server/server_context.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_callback_unregistration.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_main_thread_handoff.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/server/callback_unregistration.cpp ${CMAKE_SOURCE_DIR}/src/runtime/server/main_thread_handoff.cpp ${CMAKE_SOURCE_DIR}/src/runtime/server/server_context.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_callback_unregistration PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_callback_unregistration PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_callback_unregistration DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_callback_unregistration)
