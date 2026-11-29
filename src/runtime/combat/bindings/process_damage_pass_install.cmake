# The install of ProcessDamageServer's pass-through (process_damage_pass_install.cpp): the file of the pass-through that includes a Windows
# header (through the hook manager, runtime/hook/patching.h). The entry (process_damage_pass_entry.h) and the adjustment stay free of it.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/process_damage_pass_install.cpp")
