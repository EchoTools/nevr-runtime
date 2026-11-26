    # Player log upload (core/log_send.h, #1788, ADR 0030): the tail of the session logs goes to nevr-api when the player taps
    # "Send log", and the service answers with a short code. Header only; the files are real files in a scratch folder and the
    # answers come from a fake POST.
    add_executable(test_log_send tests/test_log_send.cpp)

    set_source_files_properties(tests/test_log_send.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_log_send PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_compile_options(test_log_send PRIVATE -Werror)

    target_link_libraries(test_log_send PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_log_send DISCOVERY_MODE PRE_TEST)
