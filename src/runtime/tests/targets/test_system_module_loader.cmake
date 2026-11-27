    add_executable(test_system_module_loader
      tests/test_system_module_loader.cpp
      lifecycle/system_module_loader.cpp)
    set_target_properties(test_system_module_loader PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_system_module_loader PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_system_module_loader PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_system_module_loader DISCOVERY_MODE PRE_TEST)
