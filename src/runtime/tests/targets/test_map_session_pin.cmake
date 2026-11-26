    # ADR 0048 decision 9: the session pin's login entries as the PC login carries them, and the pure RegistrationEntries
    # (the registration does not carry them yet: KNOWN-WRONG #2796). The pure part is core/map_session_pin.cpp, in nevr_core;
    # the byte-identical login check reads the real login_profile.cpp.
    add_executable(test_map_session_pin tests/test_map_session_pin.cpp compat/login_profile.cpp)

    set_source_files_properties(tests/test_map_session_pin.cpp compat/login_profile.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_map_session_pin PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_map_session_pin PRIVATE nevr_core GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_map_session_pin DISCOVERY_MODE PRE_TEST)
