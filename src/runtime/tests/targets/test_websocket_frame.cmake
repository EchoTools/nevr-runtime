    add_executable(test_websocket_frame
      tests/test_websocket_frame.cpp
      server/websocket_frame.cpp)

    set_source_files_properties(tests/test_websocket_frame.cpp server/websocket_frame.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_websocket_frame PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_websocket_frame PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_websocket_frame DISCOVERY_MODE PRE_TEST)
