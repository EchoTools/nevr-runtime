# The PC binding of CR15NetHealBubbleCS::Update (heal_bubble_update.cpp, docs/adr/0050-combat-message-schema.md section 10). The body
# compiles under the runtime's own flags: it needs no per-source option.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/heal_bubble_update.cpp")
