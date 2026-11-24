# test_combat_script_bundle: the four tac-mod scripts the package carries for the manifest that lists no `scripts` (cdn/combat_script_bundle.h),
# and the gate and registrar taking them with no v2 manifest (brief 14). It builds the CDN's pure sources it drives, cdn_script_gate.cpp, cdn_plan.cpp
# and cdn_scripts.cpp, and compiles no Windows header, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS; just test-native-unit).
add_executable(test_combat_script_bundle
  "${CMAKE_CURRENT_LIST_DIR}/combat_script_bundle_test.cpp"
  "${CMAKE_SOURCE_DIR}/src/cdn/cdn_script_gate.cpp"
  "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp"
  "${CMAKE_SOURCE_DIR}/src/cdn/cdn_plan.cpp")
set_target_properties(test_combat_script_bundle PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_combat_script_bundle PRIVATE -Werror)
target_include_directories(test_combat_script_bundle PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_combat_script_bundle PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_combat_script_bundle DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_combat_script_bundle)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_combat_script_bundle)
