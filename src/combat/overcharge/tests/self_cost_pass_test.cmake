find_package(nlohmann_json CONFIG REQUIRED)
# test_self_cost_pass: the PC step of OVERCHARGE's self-cost (runtime/combat/bindings/self_cost_pass.h) on a fake damageable system, a fake stock
# apply and a fake guard. A fragment of the shape src/combat/CMakeLists.txt includes. The header includes no Windows header, so the host build
# runs it too.
add_executable(test_self_cost_pass "${CMAKE_CURRENT_LIST_DIR}/self_cost_pass_test.cpp")
set_target_properties(test_self_cost_pass PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_self_cost_pass PRIVATE -Werror)
target_include_directories(test_self_cost_pass PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_self_cost_pass PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_self_cost_pass DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_self_cost_pass)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_self_cost_pass)
