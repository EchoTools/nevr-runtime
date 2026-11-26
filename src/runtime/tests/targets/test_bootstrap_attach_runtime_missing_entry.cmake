    add_library(test_bootstrap_attach_runtime_missing_entry SHARED
      tests/bootstrap_attach/runtime_missing_entry.cpp)

    set_target_properties(test_bootstrap_attach_runtime_missing_entry PROPERTIES
      PREFIX "" OUTPUT_NAME "nevr-runtime")

    bootstrap_attach_output(test_bootstrap_attach_runtime_missing_entry
      "${BOOTSTRAP_ATTACH_FIXTURE_DIR}/missing-entry")
