    add_executable(test_hooking tests/test_hooking.cpp)

    target_compile_definitions(test_hooking PRIVATE NEVR_USE_MINHOOK)

    target_include_directories(test_hooking PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_hooking PRIVATE GTest::gtest GTest::gtest_main minhook)

    gtest_discover_tests(test_hooking DISCOVERY_MODE PRE_TEST)
