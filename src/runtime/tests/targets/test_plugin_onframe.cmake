    add_library(test_plugin_onframe SHARED
      tests/plugin_onframe_test_dll.cpp)

    target_compile_definitions(test_plugin_onframe PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_onframe PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_onframe PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_onframe"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
