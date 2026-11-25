# test_item_use: the item-use relay's core (item_use.h) on the combat core's fake edge (item_use_test.cpp; docs/adr/0050-combat-message-schema.md
# sections 3 to 8, rows 1 to 5). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to
# NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it. It parses the bodies with nlohmann-json (AGENTS.md "No hand-built
# serialization"). It includes the PC edge's header (combat_host_windows.h) for the two numbers the relay ties to the edge's own, and calls
# none of the edge's functions, so it links no edge library.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_item_use "${CMAKE_CURRENT_LIST_DIR}/item_use_test.cpp")
set_target_properties(test_item_use PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_item_use PRIVATE -Werror)
target_include_directories(test_item_use PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_item_use PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_item_use DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_item_use)
