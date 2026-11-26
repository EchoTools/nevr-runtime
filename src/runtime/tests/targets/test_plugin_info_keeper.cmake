    add_library(test_plugin_info_keeper SHARED
      tests/plugin_info_keeper_test_dll.cpp)

    target_compile_definitions(test_plugin_info_keeper PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_info_keeper PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_info_keeper PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_info_keeper"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
