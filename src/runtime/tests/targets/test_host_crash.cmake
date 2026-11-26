    add_executable(test_host_crash tests/host_crash/host_crash_test.cpp)

    target_link_libraries(test_host_crash PRIVATE nlohmann_json::nlohmann_json)

    host_crash_output(test_host_crash "${HOST_CRASH_DIR}")
