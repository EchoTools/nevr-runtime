# test_podium_pages_rules: the podium terminal's rules page 2, its page state, page gate and row plan (podium_pages_rules_test.cpp).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS. The
# logic has no Windows include, so the host build (`just test-native-unit`) builds it too.
add_executable(test_podium_pages_rules "${CMAKE_CURRENT_LIST_DIR}/podium_pages_rules_test.cpp")
set_target_properties(test_podium_pages_rules PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_podium_pages_rules PRIVATE -Werror)
target_include_directories(test_podium_pages_rules PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_podium_pages_rules PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_podium_pages_rules DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_podium_pages_rules)
