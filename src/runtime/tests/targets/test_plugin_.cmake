      add_library(test_plugin_${_exports_fixture}_exports SHARED
        tests/plugin_${_exports_fixture}_exports_test_dll.cpp)

      target_compile_definitions(test_plugin_${_exports_fixture}_exports PRIVATE NEVR_PLUGIN_EXPORTS)

      target_link_libraries(test_plugin_${_exports_fixture}_exports PRIVATE nevr::plugin_sdk)

      set_target_properties(test_plugin_${_exports_fixture}_exports PROPERTIES
        PREFIX ""
        OUTPUT_NAME "test_plugin_${_exports_fixture}_exports"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
