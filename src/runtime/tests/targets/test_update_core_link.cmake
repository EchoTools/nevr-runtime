      add_executable(test_update_core_link tests/test_update_core_link.cpp)

      set_source_files_properties(tests/test_update_core_link.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

      target_include_directories(test_update_core_link PRIVATE ${CMAKE_SOURCE_DIR})

      target_link_libraries(test_update_core_link PRIVATE GTest::gtest GTest::gtest_main nevr_install)

      gtest_discover_tests(test_update_core_link DISCOVERY_MODE PRE_TEST)
