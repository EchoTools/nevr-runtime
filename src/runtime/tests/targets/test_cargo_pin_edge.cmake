    set(_cargo_pin_edge_sources tests/test_cargo_pin_edge.cpp content/cargo_pin.cpp ${_cargo_pin_edge_cdn})

    add_executable(test_cargo_pin_edge ${_cargo_pin_edge_sources})

    set_source_files_properties(${_cargo_pin_edge_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_cargo_pin_edge PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_cargo_pin_edge PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk zstd::libzstd
      nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_cargo_pin_edge DISCOVERY_MODE PRE_TEST)
