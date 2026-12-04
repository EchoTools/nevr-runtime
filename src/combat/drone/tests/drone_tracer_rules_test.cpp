// drone_tracer_rules_test: the filter that starts a drone's bullet tracer at the drone (seam D6). A drone shot's shooter record
// takes the spawn pose and no velocity; any other shot is left as the game wrote it. The facts the rule rests on are checked
// against the instruction bytes of ReVault node 100895201 (CR15NetBulletCS::FireBullet, echovr.exe 0x140CE2020) and of its
// caller CR15NetAutoTargetCS::FireBulletLocal (0x140CE2550), copied from the ReVault listing with their VAs.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "combat/drone/drone_tracer_rules.h"

namespace dt = nevr_drone_tracer;

namespace {

// Spawn pose values, distinct from zero and from one another, so a swap of the two state fields, or of two axes, fails a case.
constexpr float kPoseX = 2.5f;
constexpr float kPoseY = -3.25f;
constexpr float kPoseZ = 7.125f;
constexpr dt::Vec3 kSpawnPose = {kPoseX, kPoseY, kPoseZ};

// ---- instruction bytes from the ReVault listing (echovr.exe) ----
constexpr std::size_t kByteBits = 8;
constexpr std::size_t kDisp32Bytes = 4;
constexpr std::size_t kRel32CallBytes = 5;  // E8 rel32
constexpr std::size_t kFloatBytes = sizeof(float);
constexpr std::size_t kZAxis = 2;           // the vec3's third float, stored on its own after the MOVSD of x and y

// 0x140CE215B  MOVSD qword ptr [R14 + 0x11c], XMM0   (shooter velocity x, y)
constexpr std::array<std::uint8_t, 9> kVelocityXyStore = {0xf2, 0x41, 0x0f, 0x11, 0x86, 0x1c, 0x01, 0x00, 0x00};
// 0x140CE2164  MOV dword ptr [R14 + 0x124], EAX       (shooter velocity z)
constexpr std::array<std::uint8_t, 7> kVelocityZStore = {0x41, 0x89, 0x86, 0x24, 0x01, 0x00, 0x00};
// 0x140CE21BF  MOVSD qword ptr [R14 + 0x128], XMM0   (shooter position x, y)
constexpr std::array<std::uint8_t, 9> kPositionXyStore = {0xf2, 0x41, 0x0f, 0x11, 0x86, 0x28, 0x01, 0x00, 0x00};
// 0x140CE21CB  MOV dword ptr [R14 + 0x130], EAX       (shooter position z)
constexpr std::array<std::uint8_t, 7> kPositionZStore = {0x41, 0x89, 0x86, 0x30, 0x01, 0x00, 0x00};
constexpr std::size_t kMovsdDispAt = 5;  // F2 REX 0F 11 ModRM, then disp32
constexpr std::size_t kMovDispAt = 3;    // REX 89 ModRM, then disp32

// 0x140CE286A  CALL 0x140ce2020, inside FireBulletLocal
constexpr std::array<std::uint8_t, kRel32CallBytes> kAutoTargetCall = {0xe8, 0xb1, 0xf7, 0xff, 0xff};
// 0x140CE2848  XOR EAX, EAX. The instructions between it and the store (0x140CE284A MOV RCX,[RBP]; 0x140CE284E MOVAPS XMM3,XMM6;
// 0x140CE2851 MOV [RSP+0x38],EAX; 0x140CE2855 MOV R8,RBX) do not write EAX.
constexpr std::array<std::uint8_t, 2> kZeroEax = {0x33, 0xc0};
// 0x140CE2858  MOV dword ptr [RSP + 0x30], EAX: the call's remote argument.
constexpr std::array<std::uint8_t, 4> kRemoteStore = {0x89, 0x44, 0x24, 0x30};
constexpr std::size_t kRemoteStoreSlotAt = 3;  // 89 /r ModRM SIB, then disp8
// x86 encodings: XOR r32, r/m32 is 33 /r; MOV r/m32, r32 is 89 /r. ModRM is mod (bits 7-6), reg (5-3), rm (2-0); EAX is 0.
constexpr std::uint8_t kXorR32Opcode = 0x33;
constexpr std::uint8_t kMovRm32R32Opcode = 0x89;
constexpr unsigned kModRmModShift = 6;
constexpr unsigned kModRmRegShift = 3;
constexpr unsigned kModRmFieldMask = 7;
constexpr unsigned kModRegisterDirect = 3;
constexpr unsigned kEax = 0;
constexpr unsigned ModRmMod(std::uint8_t modrm) { return static_cast<unsigned>(modrm) >> kModRmModShift; }
constexpr unsigned ModRmReg(std::uint8_t modrm) { return (static_cast<unsigned>(modrm) >> kModRmRegShift) & kModRmFieldMask; }
constexpr unsigned ModRmRm(std::uint8_t modrm) { return static_cast<unsigned>(modrm) & kModRmFieldMask; }
// Microsoft x64: four register arguments and their 0x20-byte home area, then one 8-byte stack slot per argument.
constexpr std::size_t kRegisterArgs = 4;
constexpr std::size_t kHomeAreaBytes = 0x20;
constexpr std::size_t kStackSlotBytes = 8;
constexpr std::size_t kRemoteArgNumber = 7;  // FireBullet(cs, index, ref, speed, pose, velocity, remote, flags)

template <std::size_t N>
constexpr std::uint32_t Le32(const std::array<std::uint8_t, N>& bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < kDisp32Bytes; ++i) value |= static_cast<std::uint32_t>(bytes[at + i]) << (i * kByteBits);
  return value;
}

}  // namespace

TEST(DroneTracerRules, ANonDroneShotIsLeftAlone) { EXPECT_FALSE(dt::DroneTracerFilter(false, kSpawnPose).has_value()); }

TEST(DroneTracerRules, ADroneShotWithNoPoseIsLeftAlone) { EXPECT_FALSE(dt::DroneTracerFilter(true, std::nullopt).has_value()); }

TEST(DroneTracerRules, ADroneShotStartsAtTheSpawnPose) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  EXPECT_EQ(state->position, kSpawnPose);
}

TEST(DroneTracerRules, ADroneShotHasNoShooterVelocity) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  EXPECT_EQ(state->velocity, dt::Vec3{});
}

// Every axis is written from its own pose value, and every velocity axis is zero: a mutant that copies one axis wrong, or sets
// the velocity from the pose, fails the axis it touches.
TEST(DroneTracerRules, EveryAxisOfThePoseIsCopiedAndEveryVelocityAxisIsZero) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  for (std::size_t axis = 0; axis < dt::kAxes; ++axis) {
    SCOPED_TRACE(axis);
    EXPECT_FLOAT_EQ(state->position[axis], kSpawnPose[axis]);
    EXPECT_FLOAT_EQ(state->velocity[axis], 0.0f);
  }
}

// The record offsets the rule names are the ones FireBullet stores the shooter's velocity and position at (node 100895201).
TEST(DroneTracerRules, TheShooterOffsetsAreFireBulletsStores) {
  EXPECT_EQ(Le32(kVelocityXyStore, kMovsdDispAt), dt::kShooterVelocityOffset);
  EXPECT_EQ(Le32(kVelocityZStore, kMovDispAt), dt::kShooterVelocityOffset + kZAxis * kFloatBytes);
  EXPECT_EQ(Le32(kPositionXyStore, kMovsdDispAt), dt::kShooterPositionOffset);
  EXPECT_EQ(Le32(kPositionZStore, kMovDispAt), dt::kShooterPositionOffset + kZAxis * kFloatBytes);
}

// The drone's shot is FireBulletLocal's call of FireBullet: the call at kAutoTargetFireBulletCall reaches kFireBulletVa, and it
// passes remote 0, so FireBullet's remote == 0 path writes the shooter fields this rule then overrides.
TEST(DroneTracerRules, TheDroneShotIsFireBulletLocalsCallWithRemoteZero) {
  const auto rel = static_cast<std::int32_t>(Le32(kAutoTargetCall, 1));
  const std::uint64_t target = dt::kAutoTargetFireBulletCall + kRel32CallBytes + static_cast<std::uint64_t>(static_cast<std::int64_t>(rel));
  EXPECT_EQ(target, dt::kFireBulletVa);
  // XOR EAX, EAX: register-direct, both operands EAX, so EAX is 0.
  EXPECT_EQ(kZeroEax[0], kXorR32Opcode);
  EXPECT_EQ(ModRmMod(kZeroEax[1]), kModRegisterDirect);
  EXPECT_EQ(ModRmReg(kZeroEax[1]), kEax);
  EXPECT_EQ(ModRmRm(kZeroEax[1]), kEax);
  // That EAX is stored to the stack slot of the remote argument.
  EXPECT_EQ(kRemoteStore[0], kMovRm32R32Opcode);
  EXPECT_EQ(ModRmReg(kRemoteStore[1]), kEax);
  EXPECT_EQ(kRemoteStore[kRemoteStoreSlotAt], kHomeAreaBytes + (kRemoteArgNumber - kRegisterArgs - 1) * kStackSlotBytes);
}
