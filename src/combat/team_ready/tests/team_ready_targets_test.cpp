// Tests for combat/team_ready/team_ready_targets.h, the game's addresses and prologues of TEAM READY's script rows. The values
// are copied from the module that registers the same rows today (runtime/combat/team_ready.h, removed by the cutover that
// installs the binding); each number and each byte is compared with that header, so a pin cannot drift from the rows the
// game runs.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/team_ready/team_ready_targets.h"
#include "runtime/combat/team_ready.h"

namespace {

namespace tt = nevr_combat_team_ready;
namespace old = nevr_combat::team_ready;

TEST(TeamReadyTargets, ScriptHashIsTheOldModulesScript) {
  EXPECT_EQ(tt::kScript, old::kScript);
}

TEST(TeamReadyTargets, EveryRvaIsTheOldModulesRva) {
  EXPECT_EQ(tt::kBlueValueRva, old::kBlueValueRva);
  EXPECT_EQ(tt::kRedValueRva, old::kRedValueRva);
  EXPECT_EQ(tt::kBlueShouldExecuteRva, old::kBlueShouldExecuteRva);
  EXPECT_EQ(tt::kRedShouldExecuteRva, old::kRedShouldExecuteRva);
  EXPECT_EQ(tt::kAccessorSlotRva, old::kAccessorSlotRva);
  EXPECT_EQ(tt::kDemoFieldIdRva, old::kDemoFieldIdRva);
}

TEST(TeamReadyTargets, ValuePrologueIsTheOldModulesBytes) {
  ASSERT_EQ(sizeof tt::kValuePrologue, sizeof old::kValuePrologue);
  for (std::size_t i = 0; i < sizeof tt::kValuePrologue; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(tt::kValuePrologue[i], old::kValuePrologue[i]);
  }
}

TEST(TeamReadyTargets, ShouldExecutePrologueIsTheOldModulesBytes) {
  ASSERT_EQ(sizeof tt::kShouldExecutePrologue, sizeof old::kShouldExecutePrologue);
  for (std::size_t i = 0; i < sizeof tt::kShouldExecutePrologue; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(tt::kShouldExecutePrologue[i], old::kShouldExecutePrologue[i]);
  }
}

TEST(TeamReadyTargets, ThePrologueLengthsAreTheOnesTheRowsWereWrittenAgainst) {
  // Both value expressions start `sub rsp, 0x358; mov rax, imm64` (9 bytes); both shouldexecutes start
  // `mov [rsp+8],rbx; ...; push rbp` (16 bytes). The two rows of each kind share one array.
  constexpr std::size_t kValuePrologueBytes = 9;
  constexpr std::size_t kShouldExecutePrologueBytes = 16;
  EXPECT_EQ(sizeof tt::kValuePrologue, kValuePrologueBytes);
  EXPECT_EQ(sizeof tt::kShouldExecutePrologue, kShouldExecutePrologueBytes);
}

}  // namespace
