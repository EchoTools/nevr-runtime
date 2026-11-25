# The fragment of the drone fire_bullet_local binding (fire_bullet_local.cpp): one call (ADR 0050 section 10). The body's memcpy
# writes the message type, which has default member initialisers, so -Wno-class-memaccess is this source's own flag.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/fire_bullet_local.cpp" COMPILE_OPTIONS -Wno-class-memaccess)
