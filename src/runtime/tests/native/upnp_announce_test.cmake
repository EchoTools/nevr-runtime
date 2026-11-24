# The UPnP mapping a registration waits for, run off the game thread (server/upnp_announce.h).
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_upnp_announce
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_upnp_announce.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/server/upnp_announce.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_upnp_announce.cpp ${CMAKE_SOURCE_DIR}/src/runtime/server/upnp_announce.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_upnp_announce PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_upnp_announce PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_upnp_announce DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_upnp_announce)
