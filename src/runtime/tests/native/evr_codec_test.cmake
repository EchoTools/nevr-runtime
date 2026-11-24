# EVR codec (compat/evr_codec.cpp): platform-neutral frame parse/build and login layout, the same
# source the Quest target compiles. login_profile.cpp supplies the real profile JSON the tests parse.
# test_lobby_frame.cpp (#929, header-only compat/lobby_frame.h on top of the codec) rides in this executable.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_evr_codec
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_evr_codec.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_lobby_frame.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/login_profile.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_evr_codec.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_lobby_frame.cpp ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/login_profile.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_evr_codec PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_evr_codec PRIVATE nevr::plugin_sdk
  GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_evr_codec DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_evr_codec)
