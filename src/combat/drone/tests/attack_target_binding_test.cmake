# test_attack_target_binding: the PC binding of AttackTarget (attack_target_binding_test.cpp). The test includes the binding's source
# (src/runtime/combat/bindings/attack_target.cpp), which includes the body, so the body is compiled into this target; no library
# carries it. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to
# NEVR_COMBAT_TESTS.
add_executable(test_attack_target_binding "${CMAKE_CURRENT_LIST_DIR}/attack_target_binding_test.cpp")
set_target_properties(test_attack_target_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# -fno-strict-aliasing: the body's reinterpret_cast reads of a Vec3 (see the binding's fragment).
target_compile_options(test_attack_target_binding PRIVATE -fno-strict-aliasing -Werror)
target_include_directories(test_attack_target_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
# The binding includes the body, which includes MSVC's <intrin.h> (see attack_target_test.cmake): the host build puts the test-only
# stand-in first on this target's include path; MinGW keeps its own.
if(NEVR_HOST_UNIT_TESTS)
  target_include_directories(test_attack_target_binding BEFORE PRIVATE "${CMAKE_SOURCE_DIR}/src/combat/tests/native_include")
endif()
target_link_libraries(test_attack_target_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_attack_target_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_attack_target_binding)
