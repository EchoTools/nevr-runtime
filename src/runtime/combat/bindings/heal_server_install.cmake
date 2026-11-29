# The install of HealServer's pass-through (heal_server_install.cpp): the one binding file that includes a Windows header (through
# core/hooking.h). The binding (heal_server.cpp) and its body stay free of it; this fragment only registers the install's source.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/heal_server_install.cpp")
