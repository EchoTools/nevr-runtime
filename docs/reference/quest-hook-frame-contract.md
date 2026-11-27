<!-- moved from ADR 0003, lines 1871-1879 (Q3): NEVR_OUTSIDE_GAME_CALL sensor annotation: reference -->
**Sensor annotation.** `NEVR_OUTSIDE_GAME_CALL` (`sentinel/outside_game_call.h`) places a function in the
output section `nevr_outside_game_call`. `TestHookFramesCarryNoPersonality` reads that section from the
built library: a function inside it is not checked and its callees are not followed from it, and every
one the walk reaches is listed and compared with a reviewed list (`ComposePlan`, `AfterDlopen`). There
is no name list in the sensor. The annotation asserts that the function calls no game code, lets no
exception out and is not on the stack across a game call; a personality-bearing function that is live
across a game call fails however it is marked. `frames_sensor_test.go` pins this with synthetic graphs
and two linked probes (`frames_probe_ok`, `frames_probe_bad`).
