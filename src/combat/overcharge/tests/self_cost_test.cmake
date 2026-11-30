# test_self_cost: the self-cost clock (self_cost.h) against the real OverchargeRules. A fragment of the shape src/combat/CMakeLists.txt
# includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The rule includes no platform header, so the host build runs it too.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_self_cost "${CMAKE_CURRENT_LIST_DIR}/self_cost_test.cpp")
set_target_properties(test_self_cost PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_self_cost PRIVATE -Werror)
target_include_directories(test_self_cost PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_self_cost PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_self_cost DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_self_cost)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_self_cost)
