    add_executable(test_social_facade
      tests/test_social_facade.cpp
      patch/social_facade_object.cpp
      compat/social_names.cpp)

    target_compile_definitions(test_social_facade PRIVATE NEVR_TEST_HOOKS NEVR_USE_MINHOOK)

    set_source_files_properties(tests/test_social_facade.cpp patch/social_facade_object.cpp compat/social_names.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_social_facade PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_social_facade PRIVATE
      GTest::gtest GTest::gtest_main nevr_core minhook zstd::libzstd nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_social_facade DISCOVERY_MODE PRE_TEST)
