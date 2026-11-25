# test_item_use_relay_binding: the PC binding of the item-use relay (item_use_relay_binding_test.cpp; src/runtime/combat/bindings/item_use_relay.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The test includes
# the binding, links the PC edge (nevr_combat) and defines Log() itself, as combat_host_windows_test does. nevr_api and nlohmann_json: the
# relay's codec and runtime/compat/peer_dispatch_rules.h, which the rate tie reads, include both.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_item_use_relay_binding "${CMAKE_CURRENT_LIST_DIR}/item_use_relay_binding_test.cpp")
set_target_properties(test_item_use_relay_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_item_use_relay_binding PRIVATE -Werror)
target_include_directories(test_item_use_relay_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_item_use_relay_binding PRIVATE nevr_combat GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json nevr_api)
gtest_discover_tests(test_item_use_relay_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_item_use_relay_binding)
