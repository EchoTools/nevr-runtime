# The PC binding of HealServer (heal_server.cpp, docs/adr/0050-combat-message-schema.md section 10). The body it includes is
# src/combat/overcharge/heal_server.cpp, which needs no compile option of its own under the runtime's warnings.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/heal_server.cpp")
