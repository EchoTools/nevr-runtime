# cdn_start_rules_test.cpp (PLAN-v7 G9; header-only lifecycle/cdn_start_rules.h): the self-update trial the PC client's CDN start
# decides over pending.json, and which sets a server publishes. Compiles the engine's start unit and the names it reads.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_cdn_start_rules ${CMAKE_SOURCE_DIR}/src/runtime/tests/cdn_start_rules_test.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/cdn_start_rules_test.cpp ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
  ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_cdn_start_rules PRIVATE -Werror)
target_include_directories(test_cdn_start_rules PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_cdn_start_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_cdn_start_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_cdn_start_rules)
