# test_drone_hit_sphere_binding: the PC binding of the drone's hit sphere (drone_hit_sphere_binding_test.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it.
add_executable(test_drone_hit_sphere_binding "${CMAKE_CURRENT_LIST_DIR}/drone_hit_sphere_binding_test.cpp")
set_target_properties(test_drone_hit_sphere_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_drone_hit_sphere_binding PRIVATE -Werror)
target_include_directories(test_drone_hit_sphere_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_drone_hit_sphere_binding PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_drone_hit_sphere_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_drone_hit_sphere_binding)
