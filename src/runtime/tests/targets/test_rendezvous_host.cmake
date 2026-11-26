    add_library(test_rendezvous_host SHARED tests/rendezvous/host_shim.cpp)

    target_link_libraries(test_rendezvous_host PRIVATE nevr_host_core)

    set_target_properties(test_rendezvous_host PROPERTIES PREFIX "" OUTPUT_NAME "BugSplat64")

    rendezvous_output(test_rendezvous_host "${RENDEZVOUS_DIR}")
