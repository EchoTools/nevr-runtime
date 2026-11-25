# test_intrin_shim: the host build's test-only <intrin.h> (native_include/intrin.h, intrin_shim_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_intrin_shim "${CMAKE_CURRENT_LIST_DIR}/intrin_shim_test.cpp")
set_target_properties(test_intrin_shim PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_intrin_shim PRIVATE -Werror)
target_include_directories(test_intrin_shim PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_intrin_shim PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_intrin_shim DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_intrin_shim)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_intrin_shim)
