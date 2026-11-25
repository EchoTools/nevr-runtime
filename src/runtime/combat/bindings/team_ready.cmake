# The fragment of the TEAM READY binding (team_ready.cpp): one call (ADR 0050 section 10). Inert: nothing calls its Rows(). Its test
# target (src/combat/team_ready/tests/team_ready_binding_test.cmake) builds the same source with -Werror and no other flag.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/team_ready.cpp")
