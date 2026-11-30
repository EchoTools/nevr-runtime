# test_shared_magazine_binding: the PC binding of the shared magazine script fix (shared_magazine_binding_test.cpp; the binding
# src/runtime/combat/bindings/shared_magazine.cpp). The test compiles the binding's translation unit into itself with a fake script hook
# table and a fake Log, and calls its Register and its detours. It includes core/logging.h, which brings in the Windows headers; the native
# build (test-native-unit) builds and runs it too. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS.
add_executable(test_shared_magazine_binding "${CMAKE_CURRENT_LIST_DIR}/shared_magazine_binding_test.cpp")
set_target_properties(test_shared_magazine_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_shared_magazine_binding PRIVATE -Werror)
target_compile_definitions(test_shared_magazine_binding PRIVATE NEVR_TEST_HOOKS)
target_include_directories(test_shared_magazine_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_shared_magazine_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_shared_magazine_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_shared_magazine_binding)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_shared_magazine_binding)
