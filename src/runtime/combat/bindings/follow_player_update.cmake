# The fragment of the follow update binding (follow_player_update.cpp): one call (ADR 0050 section 10). combat.cpp installs it as the
# update's one full replacement (runtime/combat/drone.h); the body is unproven, under the departure its source names.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/follow_player_update.cpp")
