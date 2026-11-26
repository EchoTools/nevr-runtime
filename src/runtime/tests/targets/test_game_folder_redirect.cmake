    # #575: the game folder redirect's hooks, installed for real (MinHook on kernelbase.dll's file calls) in the test
    # process, with an install and an nEVR root of the test's own under the run root.
    add_executable(test_game_folder_redirect tests/test_game_folder_redirect.cpp
                   ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp)

    set_source_files_properties(tests/test_game_folder_redirect.cpp
                                ${CMAKE_SOURCE_DIR}/src/modules/platform-compat/src/game_folder_redirect.cpp hook/hook_guard.cpp
                                PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_definitions(test_game_folder_redirect PRIVATE NEVR_USE_MINHOOK)

    target_include_directories(test_game_folder_redirect PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_game_folder_redirect PRIVATE GTest::gtest GTest::gtest_main minhook nevr_core)

    gtest_discover_tests(test_game_folder_redirect DISCOVERY_MODE PRE_TEST)
