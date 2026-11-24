# test_capture_volume_set_possession: the proven body of CR15NetCaptureVolumeCS::SetPossession (cr15_net_capture_volume_cs_set_possession_test.cpp,
# beside this file; the body is src/combat/capture_volume/cr15_net_capture_volume_cs_set_possession.cpp). A fragment of the shape
# src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS, so the list `just test-auth-unit` runs
# names it, and to NEVR_NATIVE_UNIT_TESTS, so the host smoke `just test-native-unit` builds and runs it.
# The body quotes "pipeline_prelude.h", which lives in src/combat/, so that directory is on this target's include path as well.
add_executable(test_capture_volume_set_possession "${CMAKE_CURRENT_LIST_DIR}/cr15_net_capture_volume_cs_set_possession_test.cpp")
set_target_properties(test_capture_volume_set_possession PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_capture_volume_set_possession PRIVATE -Werror)
target_include_directories(test_capture_volume_set_possession PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/combat")
target_link_libraries(test_capture_volume_set_possession PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_capture_volume_set_possession DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_capture_volume_set_possession)
# It compiles no Windows header and calls no Windows function, so the host build runs it too (NEVR_NATIVE_UNIT_TESTS, the
# NEVR_HOST_UNIT_TESTS block of the root CMakeLists.txt; just test-native-unit).
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_capture_volume_set_possession)
