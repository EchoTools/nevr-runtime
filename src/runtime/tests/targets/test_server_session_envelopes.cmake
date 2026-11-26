    # The envelopes GameServerLib sends for a session lock, unlock, accept and removal (server/session_envelopes.h), the
    # GUID text they carry (server/guid_text.h) and the slot a broadcaster message names (server/slot_index.h). Header-only.
    add_executable(test_server_session_envelopes tests/test_server_session_envelopes.cpp)

    set_source_files_properties(tests/test_server_session_envelopes.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_server_session_envelopes PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_server_session_envelopes PRIVATE GTest::gtest GTest::gtest_main nevr_api)

    gtest_discover_tests(test_server_session_envelopes DISCOVERY_MODE PRE_TEST)
