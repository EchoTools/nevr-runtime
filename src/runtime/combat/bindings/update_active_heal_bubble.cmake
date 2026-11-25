# The PC binding of CR15NetHealBubbleCS::UpdateActiveHealBubble (update_active_heal_bubble.cpp, docs/adr/0050-combat-message-schema.md
# section 10). It adds no compile option of its own: its test target (src/combat/medigun/tests/update_active_heal_bubble_binding_test.cmake)
# builds the same source with -Werror and no other flag.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/update_active_heal_bubble.cpp")
