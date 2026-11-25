# test_podium_pages_binding: the PC binding's plan rows against the port's row plan and the old registration's pairing
# (podium_pages_binding_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to
# NEVR_COMBAT_TESTS. The binding includes no Windows header, so the host build (`just test-native-unit`) builds it too.
add_executable(test_podium_pages_binding "${CMAKE_CURRENT_LIST_DIR}/podium_pages_binding_test.cpp")
set_target_properties(test_podium_pages_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_podium_pages_binding PRIVATE -Werror)
target_include_directories(test_podium_pages_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_podium_pages_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_podium_pages_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_podium_pages_binding)
