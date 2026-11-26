    # #598: two builds of one fixture that logs through ctx->log, so a test can tell two plugins' ids apart.
    foreach(_logging_suffix a b)
      add_library(test_plugin_logging_${_logging_suffix} SHARED
        tests/plugin_logging_test_dll.cpp)

      target_compile_definitions(test_plugin_logging_${_logging_suffix} PRIVATE NEVR_PLUGIN_EXPORTS
        TEST_PLUGIN_NAME="test-plugin-logging-${_logging_suffix}")

      target_link_libraries(test_plugin_logging_${_logging_suffix} PRIVATE nevr::plugin_sdk)

      set_target_properties(test_plugin_logging_${_logging_suffix} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "test_plugin_logging_${_logging_suffix}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins")
    endforeach()
