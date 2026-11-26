    # nevr_config unit tests (N133 S2) — parse a sample config.yaml in isolation:
    # nested plugin args, ${VAR:?} secrets interpolation (set and unset->fail),
    # ${VAR:-default}, and unknown-top-level-key rejection. Links the real
    # nevr_config (in nevr_core) + yaml-cpp; no consumer is wired yet.
    add_executable(test_nevr_config tests/test_nevr_config.cpp)

    # The test includes only nevr_config.h (yaml-cpp-free via pImpl), so it needs
    # no yaml headers and no windows/PCH gymnastics — but skip the PCH anyway to
    # match the other test targets and keep it independent of the runtime PCH.
    set_source_files_properties(tests/test_nevr_config.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_nevr_config PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_nevr_config PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp)

    gtest_discover_tests(test_nevr_config DISCOVERY_MODE PRE_TEST)
