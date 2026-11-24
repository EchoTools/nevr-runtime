# The plugin asset registry (patch/asset_registry.cpp): std + nlohmann-json only, so it builds and runs on
# its own. The hooks that serve it to the engine (patch/plugin_assets.cpp) are in BugSplat64.dll.
# Class B in docs/audits/2026-11-23-native-unit-test-inventory.md: Windows appears only inside `#ifdef _WIN32` branches of
# headers that also build elsewhere, and the host build compiles their other branch.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_asset_registry
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_asset_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/patch/asset_registry.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_asset_registry.cpp ${CMAKE_SOURCE_DIR}/src/runtime/patch/asset_registry.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_asset_registry PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_asset_registry PRIVATE nevr::plugin_sdk
  GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_asset_registry DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_asset_registry)
