    add_executable(test_rendezvous tests/rendezvous/rendezvous_test.cpp)

    target_link_libraries(test_rendezvous PRIVATE nlohmann_json::nlohmann_json)

    rendezvous_output(test_rendezvous "${RENDEZVOUS_DIR}")
