# test_clock_pause_binding: the PC binding's rows and detours for the clocks (clock_pause_binding_test.cpp). A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs names it. nlohmann-json is found here because the announce header this test includes needs it.
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_clock_pause_binding "${CMAKE_CURRENT_LIST_DIR}/clock_pause_binding_test.cpp")
set_target_properties(test_clock_pause_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_clock_pause_binding PRIVATE -Werror)
target_include_directories(test_clock_pause_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_clock_pause_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_clock_pause_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_clock_pause_binding)
