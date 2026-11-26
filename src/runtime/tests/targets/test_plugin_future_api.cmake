    # Hermetic DLL fixtures for the real LoadLibraryExA path in
    # test_behavioral's plugin-loader diagnostics. They are placed beside the
    # test executable (under bin/plugins), which is exactly where LoadPlugins
    # resolves configured DLLs when the executable is the host module.
    add_library(test_plugin_future_api SHARED
      tests/plugin_future_api_test_dll.cpp)

    target_compile_definitions(test_plugin_future_api PRIVATE NEVR_PLUGIN_EXPORTS)

    target_link_libraries(test_plugin_future_api PRIVATE nevr::plugin_sdk)

    set_target_properties(test_plugin_future_api PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_plugin_future_api"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
