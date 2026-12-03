# fetch_start_test.cpp: the host's fetch of an absent runtime and the launch option -set-nevr-release-channel
# (core/update/fetch_start.cpp, core/update/channel_config.cpp; docs/adr/0012-static-install-root.md, docs/adr/0024-pc-self-update.md),
# over fakes of the edges. Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows
# header or calls Windows (the Win32 binding, runtime/host/runtime_fetch.cpp, is not compiled here).
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
set(_nevr_fetch_start_sources
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/fetch_start_test.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/fetch_start.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/channel_config.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/policy.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp)
add_executable(test_fetch_start ${_nevr_fetch_start_sources})
set_source_files_properties(${_nevr_fetch_start_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_fetch_start PRIVATE -Werror)
target_include_directories(test_fetch_start PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_fetch_start PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_fetch_start DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_fetch_start)
