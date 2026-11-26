    # #600: the equipment station's grid hooks (runtime/combat/station_cells.h), on a fake station script.
    add_executable(test_station_cells tests/test_station_cells.cpp combat/station_cells.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp)

    set_source_files_properties(tests/test_station_cells.cpp combat/station_cells.cpp hook/script_hooks.cpp
      hook/hook_guard.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_station_cells PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_include_directories(test_station_cells PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_station_cells PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_station_cells DISCOVERY_MODE PRE_TEST)
