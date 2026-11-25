# test_attack_target: the PC body of CR15NetAutoTargetCS::AttackTarget (attack_target_test.cpp). The test includes the body's source
# (src/combat/drone/attack_target.cpp), so the body is compiled into this target; no library carries it. A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_attack_target "${CMAKE_CURRENT_LIST_DIR}/attack_target_test.cpp")
set_target_properties(test_attack_target PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# -fno-strict-aliasing: the verbatim body reads a Vec3's x and y as one uint64 and writes float fields through reinterpret_cast
# pointers (the game's own layout reads, kept byte for byte); under strict aliasing GCC refuses them as -Werror=strict-aliasing.
target_compile_options(test_attack_target PRIVATE -fno-strict-aliasing -Werror)
target_include_directories(test_attack_target PRIVATE "${CMAKE_SOURCE_DIR}/src")
# The body includes MSVC's <intrin.h>, which the host compiler lacks (the body's bytes are proven and not edited). The host build
# (NEVR_HOST_UNIT_TESTS, just test-native-unit) puts the test-only stand-in first on this target's include path; MinGW keeps its own.
if(NEVR_HOST_UNIT_TESTS)
  target_include_directories(test_attack_target BEFORE PRIVATE "${CMAKE_SOURCE_DIR}/src/combat/tests/native_include")
endif()
target_link_libraries(test_attack_target PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_attack_target DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_attack_target)
