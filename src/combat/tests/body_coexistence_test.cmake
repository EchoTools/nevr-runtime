# test_body_coexistence: two proven reconstruction bodies (GetWeaponSlot and the heal bubble update) compiled into one translation
# unit, each inside a namespace named for it, as the PC binding of ADR 0050 section 10 compiles them. The test includes the bodies'
# sources, so no library carries a body. It compiles no Windows header and calls no Windows function, so the host build runs it too.
add_executable(test_body_coexistence "${CMAKE_CURRENT_LIST_DIR}/body_coexistence_test.cpp")
set_target_properties(test_body_coexistence PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_body_coexistence PRIVATE -Werror)
target_include_directories(test_body_coexistence PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/combat")
target_link_libraries(test_body_coexistence PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_body_coexistence DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_body_coexistence)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_body_coexistence)
