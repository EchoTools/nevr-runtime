    # #2242 (H-WALL-a): the UMBRAL VEIL wall's decision, renew rule and checked global-length patch (runtime/combat/wall_script.h),
    # on buffers and a fake script image. Pure apart from the Log() call on a refused patch (nevr_core).
    add_executable(test_wall_script tests/test_wall_script.cpp combat/wall_script.cpp)

    set_source_files_properties(tests/test_wall_script.cpp combat/wall_script.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_wall_script PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_wall_script PRIVATE GTest::gtest GTest::gtest_main nevr_core)

    gtest_discover_tests(test_wall_script DISCOVERY_MODE PRE_TEST)
