# test_fire_bullet_local_binding: the PC binding of CR15NetAutoTargetCS::FireBulletLocal (fire_bullet_local_binding_test.cpp). The test
# includes the binding's source (src/runtime/combat/bindings/fire_bullet_local.cpp), which includes the body, so no library carries it.
# The body's memcpy into the message type needs -Wno-class-memaccess on this target, as the body's own test has.
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_fire_bullet_local_binding "${CMAKE_CURRENT_LIST_DIR}/fire_bullet_local_binding_test.cpp")
set_target_properties(test_fire_bullet_local_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_fire_bullet_local_binding PRIVATE -Werror -Wno-class-memaccess)
target_include_directories(test_fire_bullet_local_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_fire_bullet_local_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_fire_bullet_local_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_fire_bullet_local_binding)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS; just test-native-unit).
# The mingw test run goes through the nested gate scope that #2843 tracks, so the native run is the one that proves it here.
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_fire_bullet_local_binding)
