# The PC binding of the item-use relay (item_use_relay.cpp, docs/adr/0050-combat-message-schema.md section 10). It imports no body: it
# binds src/combat/item_use/item_use.h to the PC edge and to the EC page, and compiles under the runtime's own flags.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/item_use_relay.cpp")
