// Tests for combat/drone/drone_muzzle_targets.h: the table equals what ReVault gave for echovr.exe (the bytes at the entries and
// call sites, the 1185-byte size, the callers), and each call's five bytes decode to the target the table names, so a VA and
// the bytes read at it cannot drift apart. The expected literals are the ones read from the disassembly, written here once more.
#include "combat/drone/drone_muzzle_targets.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

namespace dm = nevr_drone_muzzle;

namespace {

constexpr std::uint64_t kFireBulletLocalVa = 0x140ce2550ULL;
constexpr std::uint64_t kFireBulletVa = 0x140ce2020ULL;
constexpr std::uint64_t kFireBulletCallSite = 0x140ce286aULL;
constexpr std::uint64_t kTransformCallSite = 0x140ce27e3ULL;
constexpr std::uint64_t kTransformGetVa = 0x1403c4470ULL;
constexpr std::uint64_t kFireBulletLocalEnd = 0x140ce29f1ULL;  // one past the RET at 0x140ce29f0
constexpr std::size_t kFireBulletLocalSize = 1185;
constexpr std::uint8_t kCallOpcode = 0xe8;
constexpr std::uint8_t kMovR9dToHomeSlot0 = 0x44;  // mov dword ptr [rsp+0x20], r9d = 44 89 4c 24 20
constexpr std::uint8_t kMovToMemory = 0x89;
constexpr std::uint8_t kPushRbp = 0x55;
constexpr std::uint8_t kMovRbxToHomeSlot0 = 0x48;  // mov qword ptr [rsp+0x10], rbx = 48 89 5c 24 10
constexpr std::uint8_t kPushRsi = 0x56;
constexpr std::uint8_t kPushRbx = 0x53;
constexpr std::size_t kSecondByte = 1;
constexpr std::size_t kFirstPushIndex = 5;   // the byte after the five-byte home-slot store
constexpr std::size_t kSecondPushIndex = 6;
constexpr std::size_t kRel32Offset = 1;
constexpr std::size_t kRel32Bytes = 4;
constexpr std::uint64_t kByteBits = 8;

// The target of a direct call: the address after the call plus its signed rel32, computed from the five bytes.
constexpr std::uint64_t DecodeCallTarget(const dm::Call& call) {
  std::uint32_t rel = 0;
  for (std::size_t i = 0; i < kRel32Bytes; ++i) {
    rel |= static_cast<std::uint32_t>(call.bytes[kRel32Offset + i]) << (kByteBits * i);
  }
  return call.site + dm::kCallSize + static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(rel)));
}

constexpr const dm::Targets& kPc = dm::kPcTargets;

static_assert(sizeof(dm::Prologue) == dm::kPrologueSize, "a prologue is 16 bytes");
static_assert(sizeof(dm::CallBytes) == dm::kCallSize, "a call is five bytes");
static_assert(kPc.fireBulletLocal.prologue[0] == kMovR9dToHomeSlot0, "R2 starts mov [rsp+0x20], r9d");
static_assert(kPc.fireBulletLocal.prologue[kSecondByte] == kMovToMemory, "R2's first instruction is 44 89 ...");
static_assert(kPc.fireBulletLocal.prologue[kFirstPushIndex] == kPushRbp, "R2's second instruction is push rbp");
static_assert(kPc.fireBulletLocal.prologue[kSecondPushIndex] == kPushRbx, "R2 pushes rbx after rbp");
static_assert(kPc.fireBullet.prologue[0] == kMovRbxToHomeSlot0, "FireBullet starts mov [rsp+0x10], rbx");
static_assert(kPc.fireBullet.prologue[kSecondPushIndex] == kPushRsi, "FireBullet pushes rsi after rbp");
static_assert(kPc.fireBulletCall.bytes[0] == kCallOpcode && kPc.transformCall.bytes[0] == kCallOpcode, "both sites are call rel32");

}  // namespace

TEST(DroneMuzzleTargets, FunctionEntriesAreTheOnesRead) {
  EXPECT_EQ(kPc.fireBulletLocal.va, kFireBulletLocalVa);
  EXPECT_EQ(kPc.fireBullet.va, kFireBulletVa);
  EXPECT_EQ(kPc.fireBulletLocal.grade, dm::Grade::kFact);
  EXPECT_EQ(kPc.fireBullet.grade, dm::Grade::kFact);
}

TEST(DroneMuzzleTargets, FireBulletLocalSizeIsEntryToItsRet) {
  EXPECT_EQ(kPc.fireBulletLocal.size, kFireBulletLocalSize);
  EXPECT_EQ(kPc.fireBulletLocal.va + kPc.fireBulletLocal.size, kFireBulletLocalEnd);
}

TEST(DroneMuzzleTargets, PrologueBytesAreTheOnesRead) {
  const dm::Prologue r2 = {0x44, 0x89, 0x4c, 0x24, 0x20, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
  const dm::Prologue fb = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
  EXPECT_EQ(kPc.fireBulletLocal.prologue, r2);
  EXPECT_EQ(kPc.fireBullet.prologue, fb);
}

TEST(DroneMuzzleTargets, FireBulletCallDecodesToFireBullet) {
  EXPECT_EQ(kPc.fireBulletCall.site, kFireBulletCallSite);
  EXPECT_EQ(DecodeCallTarget(kPc.fireBulletCall), kFireBulletVa);
  EXPECT_EQ(kPc.fireBulletCall.target, kFireBulletVa);
}

TEST(DroneMuzzleTargets, TransformCallAtCatsPatchSiteDecodesToGet) {
  EXPECT_EQ(kPc.transformCall.site, kTransformCallSite);
  EXPECT_EQ(DecodeCallTarget(kPc.transformCall), kTransformGetVa);
  EXPECT_EQ(kPc.transformCall.target, kTransformGetVa);
}

// The muzzle moves the shot's pose copy at the WorldTeleport call inside FireBulletLocal, not at the transform call: the copy is made
// from the transform's output (0x140ce27e8..0x140ce2802) and passed to 0x140519e00 at 0x140ce2806, whose return is 0x140ce280b.
TEST(DroneMuzzleTargets, WorldTeleportCallInsideFireBulletLocalTakesTheShotsPoseCopy) {
  EXPECT_EQ(kPc.worldTeleportCall.site, 0x140ce2806u);
  EXPECT_EQ(kPc.worldTeleport.va, 0x140519e00u);
  EXPECT_EQ(DecodeCallTarget(kPc.worldTeleportCall), kPc.worldTeleport.va);
  EXPECT_EQ(kPc.worldTeleportCall.site + dm::kCallSize, 0x140ce280bu);
}

TEST(DroneMuzzleTargets, BothCallSitesLieInsideFireBulletLocal) {
  const std::uint64_t begin = kPc.fireBulletLocal.va;
  const std::uint64_t end = begin + kPc.fireBulletLocal.size;
  EXPECT_GE(kPc.fireBulletCall.site, begin);
  EXPECT_LT(kPc.fireBulletCall.site + dm::kCallSize, end + 1);
  EXPECT_GE(kPc.transformCall.site, begin);
  EXPECT_LT(kPc.transformCall.site + dm::kCallSize, end + 1);
}

TEST(DroneMuzzleTargets, CallersAreTheTwoRead) {
  EXPECT_EQ(kPc.attackTarget, 0x140caf9b0ULL);
  EXPECT_EQ(kPc.attackTargetCallSite, 0x140cb0089ULL);
  EXPECT_EQ(kPc.fireBulletNetwork, 0x140ce2a00ULL);
  EXPECT_EQ(kPc.fireBulletNetworkCallSite, 0x140ce2ba1ULL);
}

TEST(DroneMuzzleTargets, QuestTwinIsRecordedByItsSymbol) {
  EXPECT_EQ(kPc.questFireBulletLocal, 0x220bff8ULL);
}
