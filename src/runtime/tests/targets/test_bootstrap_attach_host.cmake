    # The host of the gate is the production host units (nevr_host_core) behind a shim DllMain.
    add_library(test_bootstrap_attach_host SHARED tests/bootstrap_attach/host_shim.cpp)

    target_link_libraries(test_bootstrap_attach_host PRIVATE nevr_host_core)

    set_target_properties(test_bootstrap_attach_host PROPERTIES
      PREFIX "" OUTPUT_NAME "BugSplat64")

    bootstrap_attach_output(test_bootstrap_attach_host "${BOOTSTRAP_ATTACH_DIR}")
