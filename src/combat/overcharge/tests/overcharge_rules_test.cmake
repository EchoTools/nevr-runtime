# test_overcharge_rules: the OVERCHARGE codec and the server's rule (overcharge_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_overcharge_rules "${CMAKE_CURRENT_LIST_DIR}/overcharge_rules_test.cpp")
set_target_properties(test_overcharge_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_overcharge_rules PRIVATE -Werror)
target_include_directories(test_overcharge_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_overcharge_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_overcharge_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_overcharge_rules)
