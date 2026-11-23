# test_combat_messages: the fifteen combat message ids (combat_messages_test.cpp). A fragment of the shape src/combat/CMakeLists.txt
# includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_combat_messages "${CMAKE_CURRENT_LIST_DIR}/combat_messages_test.cpp")
set_target_properties(test_combat_messages PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_combat_messages PRIVATE -Werror)
target_include_directories(test_combat_messages PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_combat_messages PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_combat_messages DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_combat_messages)
