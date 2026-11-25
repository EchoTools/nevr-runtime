# test_drone_fx_drain_rules: the NEUTRON defer write, and the follow update's driver order through the binding's adapter
# (drone_fx_drain_rules_test.cpp). The test includes the binding's source, which includes the body, so the binding and the body are
# compiled into this target and no library carries them. A fragment of the shape src/combat/CMakeLists.txt includes.
add_executable(test_drone_fx_drain_rules "${CMAKE_CURRENT_LIST_DIR}/drone_fx_drain_rules_test.cpp")
set_target_properties(test_drone_fx_drain_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_fx_drain_rules PRIVATE -Werror)
target_include_directories(test_drone_fx_drain_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_fx_drain_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_fx_drain_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_fx_drain_rules)
# It compiles no Windows header and calls no Windows function (the binding and the body it includes are host-neutral), so the host build runs it too.
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_drone_fx_drain_rules)
