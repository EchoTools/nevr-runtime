    add_library(test_plugin_partial_init_fail SHARED
      tests/plugin_partial_init_fail_test_dll.cpp)

    target_compile_definitions(test_plugin_partial_init_fail PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_partial_init_fail PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_partial_init_fail PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_partial_init_fail"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
