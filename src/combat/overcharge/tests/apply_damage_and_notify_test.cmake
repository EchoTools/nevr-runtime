# test_apply_damage_and_notify: the PC body of CR15NetDamageableCS::ApplyDamageAndNotify (apply_damage_and_notify_test.cpp). The test
# includes the body's source (src/combat/overcharge/apply_damage_and_notify.cpp), so the body is compiled into this target; no library
# carries it. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_apply_damage_and_notify "${CMAKE_CURRENT_LIST_DIR}/apply_damage_and_notify_test.cpp")
set_target_properties(test_apply_damage_and_notify PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_apply_damage_and_notify PRIVATE -Werror)
target_include_directories(test_apply_damage_and_notify PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_apply_damage_and_notify PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_apply_damage_and_notify DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_apply_damage_and_notify)
