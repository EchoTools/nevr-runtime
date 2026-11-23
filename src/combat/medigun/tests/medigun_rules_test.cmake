# test_medigun_rules: the MEDIGUN codec and rule (medigun_rules_test.cpp; docs/adr/0050-combat-message-schema.md section 4 rows 7 and 8).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the
# list `just test-auth-unit` runs names it. The codec parses its bodies with nlohmann-json (AGENTS.md "No hand-built serialization").
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_medigun_rules "${CMAKE_CURRENT_LIST_DIR}/medigun_rules_test.cpp")
set_target_properties(test_medigun_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_medigun_rules PRIVATE -Werror)
target_include_directories(test_medigun_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_medigun_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_medigun_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_medigun_rules)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_medigun_rules)
