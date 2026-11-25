# test_overcharge: the sender and the listener of the OVERCHARGE messages on the fake edge (overcharge_test.cpp). A fragment of the
# shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list
# `just test-auth-unit` runs names it. It compiles no Windows header, so the host build runs it too (every src/combat test whose source carries
# no NEVR-NATIVE-UNIT-EXCLUDED mark; just test-native-unit).
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(test_overcharge "${CMAKE_CURRENT_LIST_DIR}/overcharge_test.cpp")
set_target_properties(test_overcharge PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_overcharge PRIVATE -Werror)
target_include_directories(test_overcharge PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_overcharge PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json)
gtest_discover_tests(test_overcharge DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_overcharge)
