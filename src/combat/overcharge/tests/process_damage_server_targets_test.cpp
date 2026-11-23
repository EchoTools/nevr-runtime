// Tests for combat/overcharge/process_damage_server_targets.h: the table holds what was read from echovr.exe (the bytes and the decoded
// instructions the header's comment names), each recorded call reaches its callee by its own rel32, and the row layout is the one read.
#include "combat/overcharge/process_damage_server_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace oc = nevr_combat_overcharge;

namespace {

// The decoded first instructions: MOV R11,RSP / MOV [R11+0x20],R9 / PUSH RBP, RBX, RSI, RDI / PUSH R12 / PUSH R14 / (cut) 41.
constexpr std::array<std::uint8_t, 3> kMovR11Rsp = {0x4c, 0x8b, 0xdc};
constexpr std::array<std::uint8_t, 4> kStoreR9Home = {0x4d, 0x89, 0x4b, 0x20};
constexpr std::array<std::uint8_t, 4> kPushRbpRbxRsiRdi = {0x55, 0x53, 0x56, 0x57};
constexpr std::array<std::uint8_t, 4> kPushR12R14 = {0x41, 0x54, 0x41, 0x56};
constexpr std::uint8_t kPushR15FirstByte = 0x41;
constexpr std::size_t kStoreOffset = kMovR11Rsp.size();
constexpr std::size_t kPushOffset = kStoreOffset + kStoreR9Home.size();
constexpr std::size_t kPush2Offset = kPushOffset + kPushRbpRbxRsiRdi.size();
constexpr std::size_t kCutOffset = kPush2Offset + kPushR12R14.size();
constexpr std::uint8_t kStoreHomeDisplacement = 0x20;  // [R11+0x20] is the fourth argument's home slot (Win64: 0x8 * the 4th argument)

template <std::size_t N>
bool PrologueHas(const std::array<std::uint8_t, N>& expected, std::size_t at) {
  for (std::size_t i = 0; i < N; ++i) {
    if (oc::kProcessDamageServerPrologue[at + i] != expected[i]) return false;
  }
  return true;
}

constexpr std::uint64_t kFirstUseOfDamage = 0x140d29892;  // COMISS XMM7,XMM0: the first read of the damage
constexpr std::uint64_t kDeadTest = 0x140d297ce;          // TEST byte ptr [row+2],4: the early return
constexpr std::uint64_t kLastByte = 0x140d29e99;          // the RET

constexpr std::size_t kExpectedRowStride = 0xb8;       // IMUL R14,RDX,0xb8 at 0x140d297b4
constexpr std::size_t kExpectedStatsStride = 0x38;     // IMUL RSI,RAX,0x38 at 0x140d297c0
constexpr std::size_t kExpectedRowFlags = 2;           // TEST byte ptr [R14+R15+2],4 at 0x140d297ce
constexpr std::size_t kExpectedFirstPool = 0x1c;       // MOVSS XMM10,[R14+R15+0x1c] at 0x140d29868
constexpr std::size_t kExpectedSecondPool = 0x20;      // MOVSS XMM11,[R14+R15+0x20] at 0x140d2987b
constexpr std::size_t kExpectedFirstPoolCap = 0x20;    // MINSS XMM0,[RSI+0x20] at 0x140d298f8
constexpr std::size_t kExpectedSecondPoolCap = 0x24;   // MINSS XMM1,[RSI+0x24] at 0x140d29930
constexpr std::uint8_t kExpectedFlagFirstPoolSpent = 2;  // OR byte [row+2],2 at 0x140d298c2
constexpr std::uint8_t kExpectedFlagDead = 4;          // OR byte [row+2],4 at 0x140d29961
constexpr std::size_t kExpectedThisRows = 0x100;       // MOV R15,[RCX+0x100] at 0x140d29799
constexpr std::size_t kExpectedThisHandleTable = 0xd0; // MOV RAX,[RCX+0xd0] at 0x140d2978f
constexpr std::size_t kExpectedThisStats = 0xc0;       // MOV RAX,[RCX+0xc0] at 0x140d297c4
constexpr std::size_t kExpectedHandleStride = 4;       // MOVZX EDX,word ptr [RAX+RDX*4] at 0x140d297b0

}  // namespace

TEST(ProcessDamageServerTargets, PrologueDecodesToTheInstructionsThatWereRead) {
  EXPECT_TRUE(PrologueHas(kMovR11Rsp, 0));
  EXPECT_TRUE(PrologueHas(kStoreR9Home, kStoreOffset));
  EXPECT_TRUE(PrologueHas(kPushRbpRbxRsiRdi, kPushOffset));
  EXPECT_TRUE(PrologueHas(kPushR12R14, kPush2Offset));
  EXPECT_EQ(oc::kProcessDamageServerPrologue[kCutOffset], kPushR15FirstByte);
  EXPECT_EQ(kCutOffset + 1, oc::kPrologueBytes);
  EXPECT_EQ(oc::kProcessDamageServerPrologue[kStoreOffset + kStoreR9Home.size() - 1], kStoreHomeDisplacement);
}

TEST(ProcessDamageServerTargets, TheFunctionsExtentEndsAtTheRetThatWasRead) {
  EXPECT_EQ(oc::kProcessDamageServer + oc::kProcessDamageServerSize - 1, kLastByte);
  EXPECT_TRUE(oc::InsideProcessDamageServer(kFirstUseOfDamage));
  EXPECT_TRUE(oc::InsideProcessDamageServer(kDeadTest));
  EXPECT_FALSE(oc::InsideProcessDamageServer(kLastByte + 1));
  EXPECT_FALSE(oc::InsideProcessDamageServer(oc::kProcessDamageServer - 1));
}

TEST(ProcessDamageServerTargets, EveryRecordedCallReachesItsCalleeByItsOwnRel32) {
  EXPECT_TRUE(oc::CallDecodes(oc::kCallerSite));
  EXPECT_TRUE(oc::CallDecodes(oc::kPlayerSlotTestSite));
  EXPECT_TRUE(oc::CallDecodes(oc::kFirstPoolBrokenSite));
  EXPECT_TRUE(oc::CallDecodes(oc::kDeathSiteFirstBranch));
  EXPECT_TRUE(oc::CallDecodes(oc::kDeathSiteSecondBranch));
}

TEST(ProcessDamageServerTargets, TheOneCallerIsTheDamagePipelineAndSitsOutsideTheFunction) {
  EXPECT_EQ(oc::kCallerSite.caller, oc::kApplyDamageAndNotify);
  EXPECT_EQ(oc::kCallerSite.callee, oc::kProcessDamageServer);
  EXPECT_FALSE(oc::InsideProcessDamageServer(oc::kCallerSite.va));
}

TEST(ProcessDamageServerTargets, TheDeathSitesAreTheTwoCallsOfTheDeathNotifyAndFollowTheDeadTest) {
  EXPECT_EQ(oc::kDeathSiteFirstBranch.callee, oc::kDeathNotify);
  EXPECT_EQ(oc::kDeathSiteSecondBranch.callee, oc::kDeathNotify);
  EXPECT_GT(oc::kDeathSiteFirstBranch.va, kDeadTest);
  EXPECT_GT(oc::kDeathSiteSecondBranch.va, oc::kDeathSiteFirstBranch.va);
  EXPECT_GT(oc::kFirstPoolBrokenSite.va, kFirstUseOfDamage);
  EXPECT_LT(oc::kFirstPoolBrokenSite.va, oc::kDeathSiteFirstBranch.va);
}

TEST(ProcessDamageServerTargets, TheRowLayoutIsTheOneRead) {
  EXPECT_EQ(oc::kRowStride, kExpectedRowStride);
  EXPECT_EQ(oc::kStatsStride, kExpectedStatsStride);
  EXPECT_EQ(oc::kRowFlags, kExpectedRowFlags);
  EXPECT_EQ(oc::kRowFirstPool, kExpectedFirstPool);
  EXPECT_EQ(oc::kRowSecondPool, kExpectedSecondPool);
  EXPECT_EQ(oc::kStatsFirstPoolCap, kExpectedFirstPoolCap);
  EXPECT_EQ(oc::kStatsSecondPoolCap, kExpectedSecondPoolCap);
  EXPECT_EQ(oc::kFlagFirstPoolSpent, kExpectedFlagFirstPoolSpent);
  EXPECT_EQ(oc::kFlagDead, kExpectedFlagDead);
  EXPECT_EQ(oc::kThisRows, kExpectedThisRows);
  EXPECT_EQ(oc::kThisHandleTable, kExpectedThisHandleTable);
  EXPECT_EQ(oc::kThisStats, kExpectedThisStats);
  EXPECT_EQ(oc::kHandleStride, kExpectedHandleStride);
  EXPECT_NE(oc::kFlagDead, oc::kFlagFirstPoolSpent);
  EXPECT_EQ(oc::kFlagDead & oc::kFlagFirstPoolSpent, 0);
}
