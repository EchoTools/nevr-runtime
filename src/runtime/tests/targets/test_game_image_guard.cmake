    add_executable(test_game_image_guard
      tests/test_game_image_guard.cpp
      lifecycle/game_image_guard.cpp)
    set_target_properties(test_game_image_guard PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_game_image_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_game_image_guard PRIVATE GTest::gtest)

    gtest_discover_tests(test_game_image_guard DISCOVERY_MODE PRE_TEST)
