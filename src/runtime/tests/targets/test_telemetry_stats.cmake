    # #2099: the per-player stats read at the game writer's offsets (telemetry_snapshot.h). Plain checks, no gtest.
    add_executable(test_telemetry_stats tests/telemetry_stats_test.cpp)

    target_include_directories(test_telemetry_stats PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_test(NAME test_telemetry_stats COMMAND test_telemetry_stats)
