    add_library(test_host_crash_runtime_missing_entry SHARED
      tests/host_crash/runtime_missing_entry.cpp)

    set_target_properties(test_host_crash_runtime_missing_entry PROPERTIES
      PREFIX "" OUTPUT_NAME "nevr-runtime")

    host_crash_output(test_host_crash_runtime_missing_entry
      "${HOST_CRASH_FIXTURE_DIR}/missing-entry")
