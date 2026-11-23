# test_emit_on_death: the PC body of CR15NetDamageableCS::EmitOnDeath (emit_on_death_test.cpp). The test includes the body's source
# (src/combat/drone/emit_on_death.cpp), so the body is compiled into this target; no library carries it. A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_emit_on_death "${CMAKE_CURRENT_LIST_DIR}/emit_on_death_test.cpp")
set_target_properties(test_emit_on_death PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_emit_on_death PRIVATE -Werror)
target_include_directories(test_emit_on_death PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_emit_on_death PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_emit_on_death DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_emit_on_death)
