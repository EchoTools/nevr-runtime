# test_station_cells_binding: the inert PC binding's rows against the old registration, and the decision against the old file's functions
# (station_cells_binding_test.cpp; the binding src/runtime/combat/bindings/station_cells.cpp; the old file src/runtime/combat/station_cells.cpp,
# included by the test). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to
# NEVR_COMBAT_TESTS. The native stand-in for core/logging.h (src/combat/tests/native_include, first on the path) lets the old file's
# Log() call compile with the host compiler.
add_executable(test_station_cells_binding "${CMAKE_CURRENT_LIST_DIR}/station_cells_binding_test.cpp")
set_target_properties(test_station_cells_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_station_cells_binding PRIVATE -Werror)
target_include_directories(test_station_cells_binding BEFORE PRIVATE "${CMAKE_SOURCE_DIR}/src/combat/tests/native_include" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_station_cells_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_station_cells_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_station_cells_binding)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_station_cells_binding)
