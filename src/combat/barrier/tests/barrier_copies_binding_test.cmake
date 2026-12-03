# test_barrier_copies_binding: the PC binding of the barrier copies (barrier_copies_binding_test.cpp; the binding
# src/runtime/combat/bindings/barrier_copies.cpp, which the test includes whole): its four detour rows, their pins against the stock
# file, and the detours on a fake image. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends
# the name to NEVR_COMBAT_TESTS. The native stand-in for core/logging.h (src/combat/tests/native_include, first on the path) lets the
# binding's Log() call compile with the host compiler.
add_executable(test_barrier_copies_binding "${CMAKE_CURRENT_LIST_DIR}/barrier_copies_binding_test.cpp")
set_target_properties(test_barrier_copies_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_definitions(test_barrier_copies_binding PRIVATE NEVR_TEST_HOOKS)
target_compile_options(test_barrier_copies_binding PRIVATE -Werror)
target_include_directories(test_barrier_copies_binding BEFORE PRIVATE "${CMAKE_SOURCE_DIR}/src/combat/tests/native_include" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_barrier_copies_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_barrier_copies_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_barrier_copies_binding)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_barrier_copies_binding)
