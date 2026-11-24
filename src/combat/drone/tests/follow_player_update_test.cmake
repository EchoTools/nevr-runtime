# test_follow_player_update: the PC body of CR15NetFollowPlayerCS::Update, written from the disassembly
# (follow_player_update_test.cpp). The test includes the body's source (src/combat/drone/follow_player_update.cpp), so the body
# is compiled into this target; no library carries it. A fragment of the shape src/combat/CMakeLists.txt includes: it defines its
# target and appends the name to NEVR_COMBAT_TESTS.
add_executable(test_follow_player_update "${CMAKE_CURRENT_LIST_DIR}/follow_player_update_test.cpp")
set_target_properties(test_follow_player_update PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_follow_player_update PRIVATE -Werror)
target_include_directories(test_follow_player_update PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_follow_player_update PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_follow_player_update DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_follow_player_update)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_follow_player_update)
