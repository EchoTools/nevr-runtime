    # Legacy <-> current translator (compat/legacy_codec.cpp): platform neutral like evr_codec, so it builds
    # and runs on its own. It is not part of BugSplat64.dll until the legacy mode wires it in.
    add_executable(test_legacy_codec
      tests/test_legacy_codec.cpp
      compat/legacy_codec.cpp
      compat/evr_codec.cpp)

    set_source_files_properties(tests/test_legacy_codec.cpp compat/legacy_codec.cpp compat/evr_codec.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_legacy_codec PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_legacy_codec PRIVATE nevr::plugin_sdk
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json zstd::libzstd ZLIB::ZLIB)

    gtest_discover_tests(test_legacy_codec DISCOVERY_MODE PRE_TEST)
