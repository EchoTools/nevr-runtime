    # Stable C-string storage and direct config-accessor failure-boundary tests.
    add_executable(test_service_config
      tests/test_service_config.cpp
      tests/test_stable_string_pool.cpp
      tests/test_config_yaml_choice.cpp
      lifecycle/cli_reject.cpp
      lifecycle/config_yaml_source.cpp
      lifecycle/service_config.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      lifecycle/stable_string_pool.cpp
      ext/plugin_load_plan.cpp)

    target_compile_definitions(test_service_config PRIVATE NEVR_TEST_HOOKS)

    set_source_files_properties(
      tests/test_service_config.cpp
      tests/test_stable_string_pool.cpp
      tests/test_config_yaml_choice.cpp
      lifecycle/cli_reject.cpp
      lifecycle/config_yaml_source.cpp
      lifecycle/service_config.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      lifecycle/stable_string_pool.cpp
      ext/plugin_load_plan.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_service_config PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${CMAKE_BINARY_DIR})

    target_link_libraries(test_service_config PRIVATE
      GTest::gtest GTest::gtest_main nevr_core nevr_abi yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_service_config DISCOVERY_MODE PRE_TEST)
