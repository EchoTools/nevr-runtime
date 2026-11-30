# test_heal_server_binding: the PC binding of HealServer (heal_server_binding_test.cpp). The test includes the binding
# (src/runtime/combat/bindings/heal_server.cpp), which includes the body, so the body is compiled into this target.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_heal_server_binding "${CMAKE_CURRENT_LIST_DIR}/heal_server_binding_test.cpp")
set_target_properties(test_heal_server_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_server_binding PRIVATE -Werror)
target_include_directories(test_heal_server_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_server_binding PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_heal_server_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_server_binding)
# It includes the binding whole, which compiles no Windows header and calls no Windows function, so the host build runs it too
# (NEVR_NATIVE_UNIT_TESTS; just test-native-unit): the entry's choice between the body, the stock function and a marker is native logic.
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_heal_server_binding)
