# The install of CR15NetDamageableCS's enable and disable pass-throughs (damageable_enable_pass_install.cpp): the file of the pass-throughs
# that includes a Windows header (through the hook manager, runtime/hook/patching.h). The entries (damageable_enable_pass_entry.h) stay free
# of it. It is registered in every build, as every binding .cpp must be, and its whole body is inside #ifdef NEVR_SCENARIO_CONTROL, so only
# a scenario build compiles any code from it.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/damageable_enable_pass_install.cpp")
