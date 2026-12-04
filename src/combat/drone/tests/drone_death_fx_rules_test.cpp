// Tests for combat/drone/drone_death_fx_rules.h: the drone death explosion's queue outcome, its released-context check and the
// replay's order (runtime/combat/bindings/drone_observers.cpp QueueDeathFx, CtxUsable, SpawnDeathFx). Each
// case is one branch of the rule. The GameBytes cases check the released-context offset against the instruction bytes of
// SpawnParticleEffectNode's update, echovr.exe 0x140de5210 (ReVault node 100895253, H).
#include "combat/drone/drone_death_fx_rules.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace dfx = nevr_drone_death_fx;

namespace {

constexpr std::uint64_t kLiveDataBlock = 0x1234;     // any nonzero data block: the context was not released
constexpr std::uint64_t kReleasedDataBlock = 0;      // the block reads 0 once the context is released
constexpr std::uint64_t kOtherLiveDataBlock = 0xFFFFFFFFFFFFFFFFull;  // a second distinct live value
constexpr int kStubBit = 1;           // bit of the combination loop: the spawn stub is installed
constexpr int kUsableBit = 2;         // bit of the combination loop: the context is usable
constexpr int kStubUsableCombos = 4;  // every combination of the two bits

constexpr std::uint8_t kRexW = 0x48;          // REX.W: a 64-bit operand
constexpr std::uint8_t kMovLoad = 0x8b;       // MOV r64, r/m64
constexpr std::uint8_t kMovStoreImm = 0xc7;   // MOV r/m64, imm32
constexpr unsigned kModDisp32 = 2;            // ModRM mod 10: [reg + disp32]
constexpr unsigned kModNoDisp = 0;            // ModRM mod 00: [reg]
constexpr unsigned kRegRcx = 1;               // the node context, the update's first argument
constexpr unsigned kRegRbx = 3;               // the register the block is loaded into

}  // namespace

TEST(DroneDeathFxRules, QueueTakenNeedsNoSoundsOffNow) {
  EXPECT_EQ(dfx::QueueOutcomeOf(true), dfx::QueueOutcome::kQueued);
}

TEST(DroneDeathFxRules, QueueRefusedSwitchesTheSoundsOffNow) {
  EXPECT_EQ(dfx::QueueOutcomeOf(false), dfx::QueueOutcome::kSoundsOffNow);
}

TEST(DroneDeathFxRules, NoContextIsNeverUsable) {
  EXPECT_FALSE(dfx::CtxUsableOf(false, kLiveDataBlock));
  EXPECT_FALSE(dfx::CtxUsableOf(false, kOtherLiveDataBlock));
  EXPECT_FALSE(dfx::CtxUsableOf(false, kReleasedDataBlock));
}

TEST(DroneDeathFxRules, ReleasedContextIsNotUsable) {
  EXPECT_FALSE(dfx::CtxUsableOf(true, kReleasedDataBlock));
}

TEST(DroneDeathFxRules, LiveContextIsUsable) {
  EXPECT_TRUE(dfx::CtxUsableOf(true, kLiveDataBlock));
  EXPECT_TRUE(dfx::CtxUsableOf(true, kOtherLiveDataBlock));
}

TEST(DroneDeathFxRules, ReplayNeedsBothTheStubAndAUsableContext) {
  for (int bits = 0; bits < kStubUsableCombos; ++bits) {
    const bool stub = (bits & kStubBit) != 0;
    const bool usable = (bits & kUsableBit) != 0;
    SCOPED_TRACE(::testing::Message() << "stub=" << stub << " usable=" << usable);
    const dfx::ReplayAction want = !stub    ? dfx::ReplayAction::kSkipNoSpawnStub
                                   : !usable ? dfx::ReplayAction::kSkipReleasedContext
                                             : dfx::ReplayAction::kReplay;
    EXPECT_EQ(dfx::ReplayOf(stub, usable), want);
  }
}

TEST(DroneDeathFxRules, MissingStubIsReportedBeforeAReleasedContext) {
  EXPECT_EQ(dfx::ReplayOf(false, false), dfx::ReplayAction::kSkipNoSpawnStub);
}

TEST(DroneDeathFxRules, ReleasedContextWithAStubIsSkipped) {
  EXPECT_EQ(dfx::ReplayOf(true, false), dfx::ReplayAction::kSkipReleasedContext);
}

TEST(DroneDeathFxRules, UsableContextWithAStubIsReplayed) {
  EXPECT_EQ(dfx::ReplayOf(true, true), dfx::ReplayAction::kReplay);
}

TEST(DroneDeathFxGameBytes, TheReleasedContextOffsetIsTheNodesBlockLoad) {
  EXPECT_EQ(dfx::Disp32Of(dfx::kBlockLoadBytes), nevr_dronekill::kCtxDataBlockOffset)
      << "SpawnParticleEffectNode's update loads its data block from ctx+disp32 at 0x140de5227";
}

TEST(DroneDeathFxGameBytes, TheBlockLoadIsAQwordLoadFromTheContext) {
  EXPECT_EQ(dfx::kBlockLoadBytes[dfx::kRexIndex], kRexW);
  EXPECT_EQ(dfx::kBlockLoadBytes[dfx::kOpcodeIndex], kMovLoad);
  const std::uint8_t modrm = dfx::kBlockLoadBytes[dfx::kModRmIndex];
  EXPECT_EQ(dfx::ModOf(modrm), kModDisp32);
  EXPECT_EQ(dfx::RmOf(modrm), kRegRcx) << "the base is the context, the update's first argument";
  EXPECT_EQ(dfx::RegOf(modrm), kRegRbx);
}

TEST(DroneDeathFxGameBytes, TheFirstStateZeroWriteGoesThroughTheLoadedBlock) {
  EXPECT_EQ(dfx::kFirstBlockWriteBytes[dfx::kRexIndex], kRexW);
  EXPECT_EQ(dfx::kFirstBlockWriteBytes[dfx::kOpcodeIndex], kMovStoreImm);
  const std::uint8_t modrm = dfx::kFirstBlockWriteBytes[dfx::kModRmIndex];
  EXPECT_EQ(dfx::ModOf(modrm), kModNoDisp);
  EXPECT_EQ(dfx::RmOf(modrm), dfx::RegOf(dfx::kBlockLoadBytes[dfx::kModRmIndex]))
      << "a block of 0 makes this write fault: the replay is skipped";
}

TEST(DroneDeathFxGameBytes, TheLoadPrecedesTheWriteInsideTheUpdate) {
  EXPECT_LT(dfx::kSpawnNodeUpdateVa, dfx::kBlockLoadVa);
  EXPECT_LT(dfx::kBlockLoadVa, dfx::kFirstBlockWriteVa);
}
