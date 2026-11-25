# The fragment of the drone AttackTarget binding (attack_target.cpp): one call (ADR 0050 section 10). The body reads a Vec3's x
# and y as one uint64 through reinterpret_cast pointers (the game's own layout reads, kept byte for byte), so the binding is
# compiled without strict aliasing, as its test target is (src/combat/drone/tests/attack_target_binding_test.cmake).
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/attack_target.cpp" COMPILE_OPTIONS -fno-strict-aliasing)
