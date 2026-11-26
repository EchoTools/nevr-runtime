    # plugin_trust tests (ADR 0010, #741): the pinned root matches its digest, the policy is well formed.
    add_executable(test_plugin_trust
      tests/test_plugin_trust.cpp
      ext/plugin_trust.cpp
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp)

    set_source_files_properties(tests/test_plugin_trust.cpp ext/plugin_trust.cpp ext/plugin_signature.cpp ext/plugin_pins.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_plugin_trust PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_plugin_trust PRIVATE GTest::gtest GTest::gtest_main crypt32 advapi32)

    gtest_discover_tests(test_plugin_trust DISCOVERY_MODE PRE_TEST)
