# test_cone_edge: POWER BOOST's cone on a client (cone_edge.h, cone_edge_test.cpp): the decision per bubble, the owner, the range, the
# slack and the rate limit of a change, the link and unlink messages, the use window and the boost of this client's own damageable.
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_cone_edge "${CMAKE_CURRENT_LIST_DIR}/cone_edge_test.cpp")
set_target_properties(test_cone_edge PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_cone_edge PRIVATE -Werror)
target_include_directories(test_cone_edge PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_cone_edge PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_cone_edge DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_cone_edge)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_cone_edge)
