# test_medigun_targets: the MEDIGUN reconstruction's game addresses, held to the bytes they were read from (medigun_targets_test.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_medigun_targets "${CMAKE_CURRENT_LIST_DIR}/medigun_targets_test.cpp")
set_target_properties(test_medigun_targets PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_medigun_targets PRIVATE -Werror)
target_include_directories(test_medigun_targets PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_medigun_targets PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_medigun_targets DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_medigun_targets)
