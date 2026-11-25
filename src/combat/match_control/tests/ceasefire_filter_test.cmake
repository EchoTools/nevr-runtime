# test_ceasefire_filter: the PAUSE cease-fire filter's binding (combat/match_control/ceasefire_filter.cpp) installed under MinHook into a fake game
# image (ceasefire_filter_test.cpp), the model src/combat/equipment/tests/equip_init_test.cmake: the hook manager, the write gate and
# HookGuard are the runtime's own files, compiled in as that test compiles them. A fragment of the shape src/combat/CMakeLists.txt
# includes. It needs <windows.h> and MinHook, so its line-1 NEVR-NATIVE-UNIT-EXCLUDED mark keeps it out of the host build. The binding is
# compiled into this test and into nothing that ships (ceasefire_filter.h, INERT). nlohmann-json is found here because the announce header
# the rules include needs it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_ceasefire_filter "${CMAKE_CURRENT_LIST_DIR}/ceasefire_filter_test.cpp"
  "${CMAKE_SOURCE_DIR}/src/combat/match_control/ceasefire_filter.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/combat/write_gate.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/log/boot_log_tee.cpp")
set_target_properties(test_ceasefire_filter PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_ceasefire_filter PRIVATE -Werror)
target_compile_definitions(test_ceasefire_filter PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
target_include_directories(test_ceasefire_filter PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_ceasefire_filter PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core nlohmann_json::nlohmann_json)
gtest_discover_tests(test_ceasefire_filter DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_ceasefire_filter)
