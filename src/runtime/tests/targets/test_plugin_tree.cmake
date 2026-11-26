    # plugin_tree tests (ADR 0010, #741): a plugin's imports, delay loads and forwarders from its own directory
    # pass the same check, over fixture directories the same generator writes.
    add_executable(test_plugin_tree
      tests/test_plugin_tree.cpp
      ext/plugin_tree.cpp
      ext/plugin_signature.cpp
      ext/plugin_pins.cpp)

    set_source_files_properties(tests/test_plugin_tree.cpp ext/plugin_tree.cpp ext/plugin_signature.cpp ext/plugin_pins.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_plugin_tree PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_plugin_tree PRIVATE
      GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json crypt32 advapi32)

    gtest_discover_tests(test_plugin_tree DISCOVERY_MODE PRE_TEST)
