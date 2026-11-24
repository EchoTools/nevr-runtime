# The #405 self-check (compat/friend_request_check.h): each friend request that arrives, repeats or ends is one
# self-check result. Header only on top of the self-check unit and the party symbol table.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_friend_request_check
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_friend_request_check.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/self_check.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_friend_request_check.cpp ${CMAKE_SOURCE_DIR}/src/runtime/compat/self_check.cpp ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_friend_request_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_friend_request_check PRIVATE nevr::plugin_sdk
  GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_friend_request_check DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_friend_request_check)
