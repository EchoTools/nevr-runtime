    # plugin_signature tests (ADR 0010, #741) — the pure verifier over signed fixtures that
    # tools/gen_plugin_signature_fixtures.py writes into $NEVR_SIGFIX_DIR. Links only the
    # verifier TU and crypt32/advapi32: no game stubs, no Log. The verifier comes from nevr_host_core, the one
    # library built with NEVR_HOST_TESTING, because the throwing seam exists only there (verify_host_seams.py).
    add_executable(test_plugin_signature
      tests/test_plugin_signature.cpp)

    set_source_files_properties(tests/test_plugin_signature.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_plugin_signature PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_plugin_signature PRIVATE
      nevr_host_core GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json crypt32 advapi32)

    gtest_discover_tests(test_plugin_signature DISCOVERY_MODE PRE_TEST)
