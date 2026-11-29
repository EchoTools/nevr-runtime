# test_heal_marker: the heal marker route, the client's use and the declined count (heal_marker.h), and the binding's detour in front of
# the heal body (heal_marker_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends
# the name to NEVR_COMBAT_TESTS.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_heal_marker "${CMAKE_CURRENT_LIST_DIR}/heal_marker_test.cpp")
set_target_properties(test_heal_marker PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_heal_marker PRIVATE -Werror)
target_include_directories(test_heal_marker PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_heal_marker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_heal_marker DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_heal_marker)
# It includes the binding whole, which compiles no Windows header and calls no Windows function, so the host build runs it too
# (NEVR_NATIVE_UNIT_TESTS, the NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_heal_marker)
