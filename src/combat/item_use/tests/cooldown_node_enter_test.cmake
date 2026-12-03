# test_cooldown_node_enter: the body of R15NetAbilityCooldownNode::Enter on fake memory (cooldown_node_enter_test.cpp, the body in
# combat/item_use/cooldown_node_enter.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends
# the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it. It compiles no Windows header, so the host build (the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt) builds it too.
add_executable(test_cooldown_node_enter
  "${CMAKE_CURRENT_LIST_DIR}/cooldown_node_enter_test.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../cooldown_node_enter.cpp")
set_target_properties(test_cooldown_node_enter PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_cooldown_node_enter PRIVATE -Werror)
target_include_directories(test_cooldown_node_enter PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_cooldown_node_enter PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_cooldown_node_enter DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_cooldown_node_enter)
# The host build's list of what it builds and runs (NEVR_NATIVE_UNIT_TESTS; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_cooldown_node_enter)
