# The PC binding of CR15NetDamageableCS::ApplyDamageAndNotify (apply_damage_and_notify.cpp, docs/adr/0050-combat-message-schema.md
# section 10). No COMPILE_OPTIONS: the body and the binding compile clean under the runtime's own warnings.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/apply_damage_and_notify.cpp")
