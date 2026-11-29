# test_announcer_callouts_binding: the PC binding of the announcer callouts (announcer_callouts_binding_test.cpp). The test includes the
# binding's source (src/runtime/combat/bindings/announcer_callouts.cpp), so no library carries it. A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
# The content-set gate builds real shadows (core/resource_shadow.cpp, which includes no Windows header).
add_executable(test_announcer_callouts_binding "${CMAKE_CURRENT_LIST_DIR}/announcer_callouts_binding_test.cpp"
  "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp")
set_target_properties(test_announcer_callouts_binding PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_announcer_callouts_binding PRIVATE -Werror)
target_include_directories(test_announcer_callouts_binding PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(test_announcer_callouts_binding PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_announcer_callouts_binding DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_announcer_callouts_binding)
