# The fragment of the drone's death-explosion binding (drone_script.cpp): one call (ADR 0050 section 10). The binding is compiled
# into nevr_runtime and nothing calls it (step A of the drone cutover).
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/drone_script.cpp")
