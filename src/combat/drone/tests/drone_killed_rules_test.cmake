# test_drone_killed_rules: the drone_killed codec and the kill rule (drone_killed_rules_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
# The codec is nlohmann/json, so the fragment finds it itself; nothing else of the combat core needs it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_drone_killed_rules "${CMAKE_CURRENT_LIST_DIR}/drone_killed_rules_test.cpp")
set_target_properties(test_drone_killed_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_killed_rules PRIVATE -Werror)
target_include_directories(test_drone_killed_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_killed_rules PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr::plugin_sdk)
gtest_discover_tests(test_drone_killed_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_killed_rules)
