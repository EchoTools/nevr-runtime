# The PC binding of the barrier copies' rows (barrier_copies.cpp, docs/adr/0050-combat-message-schema.md section 10). No COMPILE_OPTIONS:
# the binding compiles clean under the runtime's own warnings.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/barrier_copies.cpp")
