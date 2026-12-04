// Tests for combat/drone/drone_kill_targets.h: the table holds what was read from echovr.exe (the bytes and the decoded instructions the
// header's comment names), and every recorded call site reaches its callee by its own rel32.
#include "combat/drone/drone_kill_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace dk = nevr_combat_drone_kill;

namespace {

constexpr std::size_t kSymbolBytes = 8;
constexpr std::size_t kBitsPerByte = 8;
constexpr std::size_t kSlotPoolsWriterSite = 0;  // kDeathNotifySites in address order: the writer's, then ProcessDamageServer's two
constexpr std::size_t kPlayerBranchSite = 1;
constexpr std::size_t kOtherBranchSite = 2;
constexpr std::uint64_t kLeaTarget = 0x141ca62af;   // LEA RDX,[0x141ca62af] at 0x140ccf3e9
constexpr std::uint32_t kJumpDisplacement = 0x200;  // 48 8b 01 ff a0 00 02 00 00 at 0x14014fcd0: MOV RAX,[RCX]; JMP [RAX+0x200]
constexpr std::uint32_t kActorRecordSlot = 0x1d8;   // CALL qword ptr [RAX+0x1d8] at 0x140ccf3cb and 0x140ccf3e3
constexpr std::uint64_t kEnableTailVa = 0x14014fcd0;

// The instructions the 16 bytes decode to (the header's comment), each whole, in order.
using Bytes5 = std::array<std::uint8_t, 5>;
constexpr Bytes5 kStoreRbxAt8 = {0x48, 0x89, 0x5c, 0x24, 0x08};     // MOV [RSP+0x8],RBX
constexpr Bytes5 kStoreRbpAt10 = {0x48, 0x89, 0x6c, 0x24, 0x10};    // MOV [RSP+0x10],RBP
constexpr Bytes5 kStoreRsiAt18 = {0x48, 0x89, 0x74, 0x24, 0x18};    // MOV [RSP+0x18],RSI
constexpr std::array<std::uint8_t, 1> kPushRdi = {0x57};
constexpr Bytes5 kStoreRbxAt20 = {0x48, 0x89, 0x5c, 0x24, 0x20};    // MOV [RSP+0x20],RBX
constexpr std::array<std::uint8_t, 1> kPushRbp = {0x55};
constexpr std::array<std::uint8_t, 1> kPushRsi = {0x56};
constexpr std::array<std::uint8_t, 2> kPushR14 = {0x41, 0x56};
constexpr std::array<std::uint8_t, 4> kSubRsp40 = {0x48, 0x83, 0xec, 0x40};
constexpr std::array<std::uint8_t, 3> kMovRsiFromRcxPlus80Cut = {0x48, 0x8b, 0xb1};  // MOV RSI,[RCX+disp32], disp32 cut by the window

template <std::size_t N>
bool PrologueHas(const dk::Prologue& prologue, const std::array<std::uint8_t, N>& expected, std::size_t& at) {
  for (std::size_t i = 0; i < N; ++i) {
    if (prologue[at + i] != expected[i]) return false;
  }
  at += N;
  return true;
}

}  // namespace

TEST(DroneKillTargets, DeathNotifyPrologueDecodesToTheThreeStoresAndPush) {
  std::size_t at = 0;
  EXPECT_TRUE(PrologueHas(dk::kDeathNotify.prologue, kStoreRbxAt8, at));
  EXPECT_TRUE(PrologueHas(dk::kDeathNotify.prologue, kStoreRbpAt10, at));
  EXPECT_TRUE(PrologueHas(dk::kDeathNotify.prologue, kStoreRsiAt18, at));
  EXPECT_TRUE(PrologueHas(dk::kDeathNotify.prologue, kPushRdi, at));
  EXPECT_EQ(at, dk::kPrologueBytes);
}

TEST(DroneKillTargets, DeferredComponentCallPrologueDecodesToTheStoreThreePushesSubAndTheCutLoad) {
  std::size_t at = 0;
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kStoreRbxAt20, at));
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kPushRbp, at));
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kPushRsi, at));
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kPushR14, at));
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kSubRsp40, at));
  EXPECT_TRUE(PrologueHas(dk::kDeferredComponentCall.prologue, kMovRsiFromRcxPlus80Cut, at));
  EXPECT_EQ(at, dk::kPrologueBytes);
}

TEST(DroneKillTargets, EveryDeathNotifySiteReachesTheDeathNotifyByItsOwnRel32) {
  for (const auto& site : dk::kDeathNotifySites) {
    EXPECT_TRUE(dk::CallDecodes(site)) << std::hex << site.va;
    EXPECT_EQ(site.callee, dk::kDeathNotify.va) << std::hex << site.va;
  }
}

TEST(DroneKillTargets, TheThreeSitesAreInTheTwoCallersAndEachInsideItsCaller) {
  EXPECT_EQ(dk::kDeathNotifySites[kSlotPoolsWriterSite].caller, dk::kSlotPoolsWriter);
  EXPECT_EQ(dk::kDeathNotifySites[kPlayerBranchSite].caller, dk::kProcessDamageServer);
  EXPECT_EQ(dk::kDeathNotifySites[kOtherBranchSite].caller, dk::kProcessDamageServer);
  EXPECT_GT(dk::kDeathNotifySites[kSlotPoolsWriterSite].va, dk::kSlotPoolsWriter);
  EXPECT_GT(dk::kDeathNotifySites[kPlayerBranchSite].va, dk::kProcessDamageServer);
  EXPECT_GT(dk::kDeathNotifySites[kOtherBranchSite].va, dk::kDeathNotifySites[kPlayerBranchSite].va);
}

TEST(DroneKillTargets, TheDispatchCallSitsInsideTheDeathNotifyAndReachesDispatchComponentEvent) {
  EXPECT_TRUE(dk::Inside(dk::kDeathNotify, dk::kDeathNotifyDispatch.va));
  EXPECT_TRUE(dk::CallDecodes(dk::kDeathNotifyDispatch));
  EXPECT_EQ(dk::kDeathNotifyDispatch.callee, dk::kDispatchComponentEvent);
}

TEST(DroneKillTargets, TheEventSymbolIsTheLittleEndianValueOfTheBytesReadAtItsAddress) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < kSymbolBytes; ++i) {
    value |= static_cast<std::uint64_t>(dk::kDeathEventSymbolBytes[i]) << (i * kBitsPerByte);
  }
  EXPECT_EQ(value, dk::kDeathEventSymbol);
  // LEA RDX,[0x141ca62af]; AND RDX,-8: the load is from the address rounded down to 8.
  constexpr std::uint64_t kAlignMask = ~static_cast<std::uint64_t>(kSymbolBytes - 1);
  EXPECT_EQ(kLeaTarget & kAlignMask, dk::kDeathEventSymbolVa);
}

TEST(DroneKillTargets, TheTwoFunctionsAreImageAddressesAndDoNotOverlap) {
  EXPECT_GE(dk::kDeathNotify.va, dk::kImageBase);
  EXPECT_GE(dk::kDeferredComponentCall.va, dk::kImageBase);
  EXPECT_LT(dk::kDeferredComponentCall.va + dk::kDeferredComponentCall.size, dk::kDeathNotify.va);
}

TEST(DroneKillTargets, TheEnableTailIsTheNineByteJumpThroughTheEnableSlot) {
  // The slot number is the jump's displacement.
  EXPECT_EQ(dk::kEnableVtableOffset, kJumpDisplacement);
  EXPECT_EQ(dk::kActorRecordVtableOffset, kActorRecordSlot);
  EXPECT_EQ(dk::kEnableTail, kEnableTailVa);
}

TEST(DroneKillTargets, TheRolesAreGradedHonestly) {
  EXPECT_EQ(dk::kDeathNotify.extent, dk::Grade::kFact);
  EXPECT_EQ(dk::kDeathNotify.role, dk::Grade::kInferred);
  EXPECT_EQ(dk::kDeferredComponentCall.role, dk::Grade::kInferred);
}

namespace {

// The node of each function, typed from revault_reconstruction_nodes (project echovr, echovr.exe) as it listed them in this
// change, and the grade of each submission (its @confidence line).
struct NodeRead {
  std::uint64_t va;
  std::uint64_t id;
  char grade;
};
constexpr std::array<NodeRead, 6> kNodesRead = {{
    {0x140ccf3a0ULL, 100895209ULL, 'H'},  // the death announcement
    {0x140160070ULL, 100895212ULL, 'M'},  // the deferred component call
    {0x14014fcd0ULL, 100895256ULL, 'H'},  // the enable tail
    {0x140d29770ULL, 100895203ULL, 'M'},  // ProcessDamageServer
    {0x140d29390ULL, 100895258ULL, 'M'},  // the slot pools writer
    {0x140510060ULL, 100895264ULL, 'H'},  // DispatchComponentEvent
}};

// The five bytes revault_read_memory returned at each call site, in kDeathNotifySites order, then the dispatch call.
using CallRead = std::array<std::uint8_t, dk::kCallInstructionBytes>;
constexpr std::array<CallRead, 3> kDeathNotifyCallsRead = {{
    {0xe8, 0x02, 0x5f, 0xfa, 0xff},  // 0x140d29499
    {0xe8, 0x3f, 0x5a, 0xfa, 0xff},  // 0x140d2995c
    {0xe8, 0xd5, 0x56, 0xfa, 0xff},  // 0x140d29cc6
}};
constexpr CallRead kDispatchCallRead = {0xe8, 0x53, 0x0c, 0x84, 0xff};  // 0x140ccf408
constexpr std::uint8_t kCallOpcode = 0xe8;
constexpr std::size_t kRel32Offset = 1;
constexpr std::size_t kRel32Bytes = 4;

std::int32_t Rel32Of(const CallRead& bytes) {
  std::uint32_t rel = 0;
  for (std::size_t i = 0; i < kRel32Bytes; ++i) {
    rel |= static_cast<std::uint32_t>(bytes[kRel32Offset + i]) << (i * kBitsPerByte);
  }
  return static_cast<std::int32_t>(rel);
}

}  // namespace

TEST(DroneKillTargets, EveryFunctionRestsOnItsReVaultNode) {
  for (std::size_t i = 0; i < kNodesRead.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "node row " << i);
    EXPECT_EQ(dk::kNodes[i].va, kNodesRead[i].va);
    EXPECT_EQ(dk::kNodes[i].id, kNodesRead[i].id);
    EXPECT_EQ(dk::kNodes[i].grade, kNodesRead[i].grade);
  }
  static_assert(dk::kNodes.size() == kNodesRead.size(), "one node per function of the table");
}

TEST(DroneKillTargets, EachRecordedRel32IsTheBytesReadAtItsSite) {
  for (std::size_t i = 0; i < kDeathNotifyCallsRead.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "site " << std::hex << dk::kDeathNotifySites[i].va);
    EXPECT_EQ(kDeathNotifyCallsRead[i][0], kCallOpcode);
    EXPECT_EQ(dk::kDeathNotifySites[i].rel32, Rel32Of(kDeathNotifyCallsRead[i]));
  }
  EXPECT_EQ(kDispatchCallRead[0], kCallOpcode);
  EXPECT_EQ(dk::kDeathNotifyDispatch.rel32, Rel32Of(kDispatchCallRead));
}
