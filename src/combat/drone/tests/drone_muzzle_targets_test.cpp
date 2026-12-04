// Tests for combat/drone/drone_muzzle_targets.h: the table equals what ReVault gave for echovr.exe (the bytes at the entries and
// call sites, the 1185-byte size, the callers), and each call's five bytes decode to the target the table names, so a VA and
// the bytes read at it cannot drift apart. The muzzle rule's aim basis (runtime/patch/dronemuzzle_rules.h) is checked against
// AttackTarget's (node 100895213). The expected literals are the ones read from the disassembly, written here once more.
#include "combat/drone/drone_muzzle_targets.h"
#include "runtime/patch/dronemuzzle_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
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

TEST(DroneMuzzleTargets, TransformCallInsideFireBulletLocalDecodesToGet) {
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

namespace {

// The node of each function, typed from revault_reconstruction_nodes (project echovr, echovr.exe) as it listed them in this
// change, and the grade of each submission (its @confidence line).
struct NodeRead {
  std::uint64_t va;
  std::uint64_t id;
  char grade;
};
constexpr std::array<NodeRead, 6> kNodesRead = {{
    {0x140ce2550ULL, 100895215ULL, 'M'},  // FireBulletLocal
    {0x140ce2020ULL, 100895201ULL, 'M'},  // CR15NetBulletCS::FireBullet
    {0x1403c4470ULL, 100895257ULL, 'M'},  // get
    {0x140519e00ULL, 100895255ULL, 'M'},  // the pose compose at the 0x140ce2806 call
    {0x140caf9b0ULL, 100895213ULL, 'M'},  // AttackTarget
    {0x140ce2a00ULL, 100895259ULL, 'M'},  // FireBulletNetwork
}};

// The bytes revault_read_memory returned at the two callers' calls of R2 and at FireBulletNetwork's MOV R9D,1.
constexpr dm::CallBytes kAttackTargetCallRead = {0xe8, 0xc2, 0x24, 0x03, 0x00};
constexpr dm::CallBytes kFireBulletNetworkCallRead = {0xe8, 0xaa, 0xf9, 0xff, 0xff};
constexpr std::array<std::uint8_t, 6> kMovR9dOneRead = {0x41, 0xb9, 0x01, 0x00, 0x00, 0x00};
constexpr std::uint64_t kFireBulletNetworkSize = 460;  // node 100895259: RET at 0x140ce2bcb

}  // namespace

TEST(DroneMuzzleTargets, EveryFunctionRestsOnItsReVaultNode) {
  static_assert(dm::kNodes.size() == kNodesRead.size(), "one node per function of the table");
  for (std::size_t i = 0; i < kNodesRead.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "node row " << i);
    EXPECT_EQ(dm::kNodes[i].va, kNodesRead[i].va);
    EXPECT_EQ(dm::kNodes[i].id, kNodesRead[i].id);
    EXPECT_EQ(dm::kNodes[i].grade, kNodesRead[i].grade);
  }
}

TEST(DroneMuzzleTargets, BothCallersCallsAreTheBytesReadAndReachFireBulletLocal) {
  EXPECT_EQ(dm::kAttackTargetCall.site, kPc.attackTargetCallSite);
  EXPECT_EQ(dm::kAttackTargetCall.bytes, kAttackTargetCallRead);
  EXPECT_EQ(DecodeCallTarget(dm::kAttackTargetCall), kFireBulletLocalVa);
  EXPECT_EQ(dm::kAttackTargetCall.target, kFireBulletLocalVa);
  EXPECT_EQ(dm::kFireBulletNetworkCall.site, kPc.fireBulletNetworkCallSite);
  EXPECT_EQ(dm::kFireBulletNetworkCall.bytes, kFireBulletNetworkCallRead);
  EXPECT_EQ(DecodeCallTarget(dm::kFireBulletNetworkCall), kFireBulletLocalVa);
  EXPECT_EQ(dm::kFireBulletNetworkCall.target, kFireBulletLocalVa);
}

// FireBulletNetwork passes 1 as R2's fourth argument: the MOV R9D,1 sits inside it, before its call of R2.
TEST(DroneMuzzleTargets, FireBulletNetworkSetsTheFourthArgumentToOneBeforeItsCall) {
  EXPECT_EQ(dm::kFireBulletNetworkFlagBytes, kMovR9dOneRead);
  EXPECT_GT(dm::kFireBulletNetworkFlagSite, kPc.fireBulletNetwork);
  EXPECT_LT(dm::kFireBulletNetworkFlagSite + dm::kFireBulletNetworkFlagBytes.size(), dm::kFireBulletNetworkCall.site + 1);
  EXPECT_LT(dm::kFireBulletNetworkCall.site + dm::kCallSize, kPc.fireBulletNetwork + kFireBulletNetworkSize);
}

namespace {

// AttackTarget's aim basis as node 100895213 (M) computes it, 0x140cafec6..0x140cb0022, for a unit direction f: row 0 is
// (fz, 0, -fx), unscaled; row 1 is (fy * -fx, fz*fz - (-fx)*fx, -(fz * fy)) times 1 / its length; row 2 is f. Written here from the
// node's arithmetic, not from runtime/patch/dronemuzzle_rules.h, so the rule's basis is checked against the game's.
constexpr std::size_t kAxes = 3;
constexpr std::size_t kX = 0;
constexpr std::size_t kY = 1;
constexpr std::size_t kZ = 2;
using Vec = std::array<double, kAxes>;
struct GameBasis {
  Vec row0;
  Vec row1;
  Vec row2;
};
GameBasis AttackTargetBasis(const Vec& f) {
  const double nfx = -f[kX];
  const Vec up = {f[kY] * nfx, f[kZ] * f[kZ] - nfx * f[kX], -(f[kZ] * f[kY])};
  const double invU = 1.0 / std::sqrt(up[kX] * up[kX] + up[kY] * up[kY] + up[kZ] * up[kZ]);
  return {{f[kZ], 0.0, nfx}, {up[kX] * invU, up[kY] * invU, up[kZ] * invU}, f};
}

constexpr std::array<float, kAxes> kRootAt = {0.0f, 0.0f, 0.0f};
constexpr double kBasisTol = 2e-6;
constexpr double kPi = 3.14159265358979323846;
constexpr double kYawStep = kPi / 9.0;
constexpr double kPitchLimit = 1.4;
constexpr double kPitchStep = 0.2;
constexpr double kSpeed = 1.0;
constexpr float kFrame = 1.0f / 90.0f;
constexpr int kMinCases = 200;

}  // namespace

// MuzzleMove's spawn is root + kMuzzle in (X, Y, Z) - back * Z, with X = AttackTarget's row 0 over its length, Y = its row 1 and Z = its
// row 2 (node 100895213): the shot velocity is speed * f (0x140cb0054..0x140cb0089), so the rule rebuilds the game's basis from it.
TEST(DroneMuzzleTargets, TheMuzzleRulesBasisIsAttackTargetsRows) {
  namespace rules = nevr_dronemuzzle;
  int cases = 0;
  for (double yaw = -kPi; yaw < kPi; yaw += kYawStep) {
    for (double pitch = -kPitchLimit; pitch <= kPitchLimit; pitch += kPitchStep) {
      const Vec f = {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
      const GameBasis g = AttackTargetBasis(f);
      const double l0 = std::sqrt(g.row0[kX] * g.row0[kX] + g.row0[kZ] * g.row0[kZ]);
      const std::array<float, kAxes> v = {static_cast<float>(kSpeed * f[kX]), static_cast<float>(kSpeed * f[kY]),
                                          static_cast<float>(kSpeed * f[kZ])};
      std::array<float, kAxes> got = {};
      ASSERT_TRUE(rules::MuzzleMove(kRootAt.data(), v.data(), kFrame, got.data()));
      const double back = kSpeed * static_cast<double>(rules::ClampDt(kFrame));
      for (std::size_t k = 0; k < kAxes; ++k) {
        const double want = rules::kMuzzle[kX] * (g.row0[k] / l0) + rules::kMuzzle[kY] * g.row1[k] + rules::kMuzzle[kZ] * g.row2[k] -
                            back * g.row2[k];
        EXPECT_NEAR(got[k], want, kBasisTol) << "yaw " << yaw << " pitch " << pitch << " axis " << k;
      }
      ++cases;
    }
  }
  EXPECT_GT(cases, kMinCases);
}
