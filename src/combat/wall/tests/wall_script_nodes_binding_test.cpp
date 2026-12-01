// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of the UMBRAL VEIL wall script nodes on a fake image, and script_hooks.cpp include of winsock2.h, fatal error winsock2.h No such file
// test_wall_script_nodes_binding: the PC binding of the UMBRAL VEIL wall's two stock node bodies (src/runtime/combat/bindings/
// wall_script_nodes.cpp, which includes runtime/combat/wall_script_nodes.h). The bodies are unproven (#2760) and inert: no
// script row names their RVAs, so loading the wall script installs nothing. This test checks the exposure and the absence.
#include <cstdint>

#include "gtest/gtest.h"
#include "runtime/combat/bindings/wall_script_nodes.cpp"
#include "runtime/hook/script_hooks.h"

namespace {

constexpr std::uint64_t kWallScript = 0xac4e9374a146d3a4ULL;  // ac4e9374a146d3a4.dll, the barrier wall actor

TEST(WallScriptNodesBinding, BothBodiesAreExposedByTheBinding) {
  using nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::EnableComponentNodeEvaluate;
  using nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::ShowModelNodeEvaluate;
  EXPECT_NE(&ShowModelNodeEvaluate, nullptr);
  EXPECT_NE(&EnableComponentNodeEvaluate, nullptr);
}

TEST(WallScriptNodesBinding, LoadingTheWallScriptInstallsNoBody) {
  nevr_script_hooks::ResetForTest();
  std::uint8_t image[0x200] = {};
  nevr_script_hooks::OnLoaded(kWallScript, image);
  EXPECT_EQ(nevr_script_hooks::HookedModules(), 0u);
  nevr_script_hooks::OnUnloading(kWallScript, image);
  nevr_script_hooks::ResetForTest();
}

}  // namespace
