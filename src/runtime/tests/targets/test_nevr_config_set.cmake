    # NevrConfig::Set (#2060): the first config.yaml writer, tested only through the interface. Same link as test_nevr_config.
    add_executable(test_nevr_config_set tests/test_nevr_config_set.cpp)

    set_source_files_properties(tests/test_nevr_config_set.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_nevr_config_set PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_nevr_config_set PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp)

    gtest_discover_tests(test_nevr_config_set DISCOVERY_MODE PRE_TEST)
