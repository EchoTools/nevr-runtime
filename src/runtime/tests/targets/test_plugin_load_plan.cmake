    # plugin_load_plan tests (N134 S6) — the PURE core of the config-driven plugin
    # loader: BuildLoadPlan (ordered selection with enabled flag, file defaulting,
    # required/target carry), ArgsToJson (the v4 args_json contract), and
    # ChoosePluginInit (v4-preferred/v3-fallback). Compiles plugin_load_plan.cpp
    # directly (the same TU nevr_runtime links) + nevr_core (nevr_config) + yaml-cpp
    # + nlohmann-json. No game stubs: the builder has no windows/Log/extern deps.
    # The LoadLibrary-entangled loader (plugin_loader.cpp) is NOT linked here — it
    # is exercised by the differential server run.
    add_executable(test_plugin_load_plan
      tests/test_plugin_load_plan.cpp
      ext/plugin_load_plan.cpp
      ext/plugin_manifest.cpp)

    set_source_files_properties(tests/test_plugin_load_plan.cpp ext/plugin_load_plan.cpp
      ext/plugin_manifest.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_plugin_load_plan PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_plugin_load_plan PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_plugin_load_plan DISCOVERY_MODE PRE_TEST)
