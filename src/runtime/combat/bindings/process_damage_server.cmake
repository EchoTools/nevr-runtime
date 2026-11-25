# The PC binding of CR15NetDamageableCS::ProcessDamageServer (process_damage_server.cpp, docs/adr/0050-combat-message-schema.md
# section 10). Its body keeps one flag its own text needs: the body declares `uint64_t id` in the health-kill path and never reads
# it, which -Wunused-variable reports under the runtime's warnings. The flag is named here, on this one source only.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/process_damage_server.cpp" COMPILE_OPTIONS -Wno-unused-variable)
