# test_payload_pre_track_mover: the body of CR15NetPayloadCS::UpdatePreTrackMover (cr15_net_payload_cs_update_pre_track_mover.cpp,
# beside this directory, REVIEW grade), run on fake objects (cr15_net_payload_cs_update_pre_track_mover_test.cpp, beside this file).
# A fragment of the shape src/combat/CMakeLists.txt includes: it defines its target and appends the name to NEVR_COMBAT_TESTS.
# The body quotes "pipeline_prelude.h", which lives in src/combat/, so that directory is on this target's include path as well.
add_executable(test_payload_pre_track_mover "${CMAKE_CURRENT_LIST_DIR}/cr15_net_payload_cs_update_pre_track_mover_test.cpp")
# -Wno-parentheses: the body (line 662, the body is byte-for-byte) reads `numAttackers != 0 & numDefenders != 0`, a bitwise and of two
# bools that the reconstruction keeps as the original does. Its value is the same as && (both operands are bool and have no effect), so
# the warning is about the body`s own text. This is the only per-target option; the body is compiled nowhere else.
set_target_properties(test_payload_pre_track_mover PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_compile_options(test_payload_pre_track_mover PRIVATE -Werror -Wno-parentheses)
target_include_directories(test_payload_pre_track_mover PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/combat")
target_link_libraries(test_payload_pre_track_mover PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_payload_pre_track_mover DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_COMBAT_TESTS test_payload_pre_track_mover)
# The body and its fakes compile with no Windows header and call no Windows function, so the host build runs it too.
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_payload_pre_track_mover)
