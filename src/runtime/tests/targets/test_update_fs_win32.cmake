    # The PC UpdateFs (core/update/fs.h) on its own, against a temp folder: every operation the engine asks of it.
    add_executable(test_update_fs_win32
      tests/test_update_fs_win32.cpp
      lifecycle/update_fs_win32.cpp)

    set_source_files_properties(tests/test_update_fs_win32.cpp lifecycle/update_fs_win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_update_fs_win32 PRIVATE -Werror)

    target_include_directories(test_update_fs_win32 PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_update_fs_win32 PRIVATE GTest::gtest GTest::gtest_main)

    gtest_discover_tests(test_update_fs_win32 DISCOVERY_MODE PRE_TEST)
