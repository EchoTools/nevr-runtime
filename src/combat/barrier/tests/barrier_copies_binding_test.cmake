# test_barrier_copies_binding: the PC binding of the barrier copies (barrier_copies_binding_test.cpp). The test includes the binding's
# source (src/runtime/combat/bindings/barrier_copies.cpp) and stubs the script hook table, so no library carries it. A fragment of the
# shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_barrier_copies_binding "${CMAKE_CURRENT_LIST_DIR}/barrier_copies_binding_test.cpp")
set_target_properties(test_barrier_copies_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_barrier_copies_binding PRIVATE -Werror)
target_include_directories(test_barrier_copies_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_barrier_copies_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_barrier_copies_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_barrier_copies_binding)
