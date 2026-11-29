# The install of ApplyDamageAndNotify's pass-through (apply_damage_pass_install.cpp): the file of the apply pass-through that includes a Windows
# header (through the hook manager, runtime/hook/patching.h). The entry (apply_damage_pass_entry.h) stays free of it.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/apply_damage_pass_install.cpp")
