    add_executable(test_bootstrap_attach tests/bootstrap_attach/attach_test.cpp)

    target_link_libraries(test_bootstrap_attach PRIVATE nlohmann_json::nlohmann_json)

    bootstrap_attach_output(test_bootstrap_attach "${BOOTSTRAP_ATTACH_DIR}")
