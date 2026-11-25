# test_equip_init: the EquipInit observer's binding (combat/equipment/equip_init.cpp) installed under MinHook into a fake game
# image (equip_init_test.cpp), the model src/runtime/tests/test_combat_bullet_spawn.cpp: the hook manager, the write gate and
# HookGuard are the runtime's own files, compiled in as that test compiles them. A fragment of the shape
# src/combat/CMakeLists.txt includes. It needs <windows.h> and MinHook, so the NEVR-NATIVE-UNIT-EXCLUDED mark in
# equip_init_test.cpp keeps it out of the host build. The binding is compiled into this test, and into nevr_runtime through its bindings fragment (equip_init.h).
add_executable(test_equip_init "${CMAKE_CURRENT_LIST_DIR}/equip_init_test.cpp"
  "${CMAKE_SOURCE_DIR}/src/combat/equipment/equip_init.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/combat/write_gate.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/hook/hook_guard.cpp"
  "${CMAKE_SOURCE_DIR}/src/runtime/log/boot_log_tee.cpp")
set_target_properties(test_equip_init PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_equip_init PRIVATE -Werror)
target_compile_definitions(test_equip_init PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)
target_include_directories(test_equip_init PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_equip_init PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)
gtest_discover_tests(test_equip_init DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_equip_init)
