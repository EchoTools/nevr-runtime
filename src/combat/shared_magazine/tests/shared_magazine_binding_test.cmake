# test_shared_magazine_binding: the inert PC binding's rows against the old registration (shared_magazine_binding_test.cpp; the binding
# src/runtime/combat/bindings/shared_magazine.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS. The binding and the old header compile with no Windows header, so the host build runs it too.
add_executable(test_shared_magazine_binding "${CMAKE_CURRENT_LIST_DIR}/shared_magazine_binding_test.cpp")
set_target_properties(test_shared_magazine_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_shared_magazine_binding PRIVATE -Werror)
target_include_directories(test_shared_magazine_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_shared_magazine_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_shared_magazine_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_shared_magazine_binding)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_shared_magazine_binding)
