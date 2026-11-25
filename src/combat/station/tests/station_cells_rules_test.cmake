# test_station_cells_rules: the decision of the equipment station's icon grids (station_cells_rules_test.cpp;
# src/combat/station/station_cells_rules.h). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and
# appends the name to NEVR_COMBAT_TESTS. The header compiles no Windows header, so the host build runs it too.
add_executable(test_station_cells_rules "${CMAKE_CURRENT_LIST_DIR}/station_cells_rules_test.cpp")
set_target_properties(test_station_cells_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_station_cells_rules PRIVATE -Werror)
target_include_directories(test_station_cells_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_station_cells_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_station_cells_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_station_cells_rules)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_station_cells_rules)
