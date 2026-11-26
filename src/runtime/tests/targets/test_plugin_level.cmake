    # #1094: a plugin that reads the main level from its init, per-frame and state-change contexts.
    add_library(test_plugin_level SHARED
      tests/plugin_level_test_dll.cpp)

    target_compile_definitions(test_plugin_level PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_level PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_level PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_level"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
