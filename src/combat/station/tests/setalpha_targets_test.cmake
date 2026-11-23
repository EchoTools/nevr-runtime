# test_setalpha_targets: the station-icon observer's SetAlpha pin, held to the bytes it was read from (setalpha_targets_test.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_setalpha_targets "${CMAKE_CURRENT_LIST_DIR}/setalpha_targets_test.cpp")
set_target_properties(test_setalpha_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_setalpha_targets PRIVATE -Werror)
target_include_directories(test_setalpha_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_setalpha_targets PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_setalpha_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_setalpha_targets)
