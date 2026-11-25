# The fragment of the spawn-orb PAUSE binding (orb_pause.cpp): one call (ADR 0050 section 10). The source is compiled into
# nevr_runtime; no caller installs it yet.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/orb_pause.cpp")
