    # plugin_broadcast_test.cpp (plugin API v10, ext/plugin_broadcast.cpp): the host's three broadcast calls a plugin's context
    # points at, against the handler table and the typed-message half (compat/peer_message.cpp): the status each answer maps to,
    # a handler reached by a delivered message, one handler per type, a plugin's handlers removed at its end, the records.
    add_executable(test_plugin_broadcast tests/plugin_broadcast_test.cpp ext/plugin_broadcast.cpp compat/peer_message.cpp)

    set_source_files_properties(tests/plugin_broadcast_test.cpp ext/plugin_broadcast.cpp compat/peer_message.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_plugin_broadcast PRIVATE -Werror)

    target_include_directories(test_plugin_broadcast PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_plugin_broadcast PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json nevr_api nevr_core
      nevr::plugin_sdk)

    gtest_discover_tests(test_plugin_broadcast DISCOVERY_MODE PRE_TEST)
