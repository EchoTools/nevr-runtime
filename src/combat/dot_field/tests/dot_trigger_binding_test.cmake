# test_dot_trigger_binding: the PC binding of the DOT trigger script's hooks (dot_trigger_binding_test.cpp; src/runtime/combat/bindings/dot_trigger.cpp).
# The test compiles the binding's translation unit (src/runtime/combat/bindings/dot_trigger.cpp) into itself to check the rows and the log
# line. It includes core/logging.h, which brings in the Windows headers; the native build (test-native-unit) builds and runs it too.
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_dot_trigger_binding "${CMAKE_CURRENT_LIST_DIR}/dot_trigger_binding_test.cpp")
set_target_properties(test_dot_trigger_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_dot_trigger_binding PRIVATE -Werror)
target_compile_definitions(test_dot_trigger_binding PRIVATE NEVR_TEST_HOOKS)
target_include_directories(test_dot_trigger_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_dot_trigger_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_dot_trigger_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_dot_trigger_binding)
