    # FillRegistrationMetadata (server/registration_metadata.cpp) over an install this test lays out, with config.yaml, the combat
    # module's features and the plugin level registrations stood in for.
    add_executable(test_registration_metadata tests/test_registration_metadata.cpp server/registration_metadata.cpp
      server/installed_levels.cpp)

    set_source_files_properties(tests/test_registration_metadata.cpp server/registration_metadata.cpp
      server/installed_levels.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_registration_metadata PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_registration_metadata PRIVATE GTest::gtest GTest::gtest_main nevr_core zstd::libzstd
      nlohmann_json::nlohmann_json nevr_api nevr::plugin_sdk)

    gtest_discover_tests(test_registration_metadata DISCOVERY_MODE PRE_TEST)
