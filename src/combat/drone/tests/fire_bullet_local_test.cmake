# test_fire_bullet_local: the body of CR15NetAutoTargetCS::FireBulletLocal (ReVault node 100895215, grade M), run on fake objects (fire_bullet_local_test.cpp, beside this file).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list
# `just test-auth-unit` runs names it. The test includes the body's source (src/combat/drone/fire_bullet_local.cpp; ReVault node
# 100895215, grade M), so the body's templates are defined in its translation unit; the body's memcpy into
# a type with default member initialisers needs -Wno-class-memaccess on this target (this target's own flag, since the body is compiled
# here and not in a library).
add_executable(test_fire_bullet_local "${CMAKE_CURRENT_LIST_DIR}/fire_bullet_local_test.cpp")
set_target_properties(test_fire_bullet_local PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_fire_bullet_local PRIVATE -Werror -Wno-class-memaccess)
target_include_directories(test_fire_bullet_local PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_fire_bullet_local PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_fire_bullet_local DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_fire_bullet_local)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_fire_bullet_local)
