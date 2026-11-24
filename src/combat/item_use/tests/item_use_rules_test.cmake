# test_item_use_rules: the item_use request and the four outcomes of the item-use codec, and the item-use rule (the server's decision
# on a request, a client's on an outcome) (item_use_rules_test.cpp; docs/adr/0050-combat-message-schema.md sections 3 and 4 rows 1 to
# 5). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so
# the list `just test-auth-unit` runs names it. The codec parses its bodies with nlohmann-json (AGENTS.md "No hand-built
# serialization"), and the rule's cases tie two numbers to src/runtime/patch/ec_rules.h.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_item_use_rules "${CMAKE_CURRENT_LIST_DIR}/item_use_rules_test.cpp")
set_target_properties(test_item_use_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_item_use_rules PRIVATE -Werror)
target_include_directories(test_item_use_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_item_use_rules PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_item_use_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_item_use_rules)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_item_use_rules)
