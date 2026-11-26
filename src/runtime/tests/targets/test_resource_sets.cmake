    # #2161: plugin resource sets: the format (nevr/resource_set.h), the registry and its mount checks
    # (core/resource_set_registry.cpp), the shadow it builds (core/resource_shadow.cpp) and the PE image mapping
    # (patch/image_file_range.h), and a map's file set's shared rules with the portable SHA-256 its re-hash uses
    # (quest/data/sha256.cpp; docs/adr/0048 decision 5). std, zstd and the SDK only.
    add_executable(test_resource_sets
      tests/test_resource_sets.cpp
      "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp")

    set_source_files_properties(tests/test_resource_sets.cpp "${CMAKE_SOURCE_DIR}/src/core/resource_set_registry.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp" "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp"
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_resource_sets PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_resource_sets PRIVATE nevr::plugin_sdk GTest::gtest GTest::gtest_main zstd::libzstd)

    gtest_discover_tests(test_resource_sets DISCOVERY_MODE PRE_TEST)
