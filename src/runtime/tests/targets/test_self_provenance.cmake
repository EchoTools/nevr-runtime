    # self_provenance tests (#842, ADR 0010 section 1): the label for a signed release, an unsigned build and a dev version,
    # and the module's own file read through the verifier. Compiles the decision and the verifier only, no game.
    add_executable(test_self_provenance
      tests/test_self_provenance.cpp
      ext/self_provenance.cpp
      ext/plugin_signature.cpp)

    set_source_files_properties(tests/test_self_provenance.cpp ext/self_provenance.cpp ext/plugin_signature.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_self_provenance PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_self_provenance PRIVATE GTest::gtest GTest::gtest_main crypt32 advapi32)

    gtest_discover_tests(test_self_provenance DISCOVERY_MODE PRE_TEST)
