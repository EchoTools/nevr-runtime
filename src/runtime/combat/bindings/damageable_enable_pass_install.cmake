# The install of CR15NetDamageableCS's enable and disable pass-throughs (damageable_enable_pass_install.cpp): the file of the pass-throughs
# that includes a Windows header (through the hook manager, runtime/hook/patching.h). The entries (damageable_enable_pass_entry.h) stay free
# of it. It is registered and compiled in every build: a client installs it in every build (combat.cpp StartLocalUse), a server only in a
# scenario build.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/damageable_enable_pass_install.cpp")
