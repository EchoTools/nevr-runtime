    # #2161: a plugin that carries a resource set in its own file and registers it from its init.
    add_library(test_plugin_resources SHARED
      tests/plugin_resources_test_dll.cpp)

    target_compile_definitions(test_plugin_resources PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_resources PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_resources PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_resources"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
