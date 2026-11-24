# PLAN-v7 H-CTRL (#2242): the gear controller's chain decisions and the equip cell's chain words, on a fake cell (pure).
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_gear_controller ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_gear_controller.cpp ${CMAKE_SOURCE_DIR}/src/runtime/combat/gear_controller.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_gear_controller.cpp ${CMAKE_SOURCE_DIR}/src/runtime/combat/gear_controller.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_gear_controller PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_gear_controller PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_gear_controller DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_gear_controller)
