// The decision half of the shared magazine's frisbee-disable skip (runtime/combat/shared_magazine_rules.h): node 849d6789 is
// skipped for a dot or a drone whose type was read, and only then; and the constants the detour and its pin rows use.
//
// NOT shown here: the MinHook detour and the pin rows (shared_magazine.cpp, verified at Round 2 on the live game and by
// src/runtime/tests/test_shared_magazine.cpp under Wine), and the shipped script's bytes in a run.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "runtime/combat/shared_magazine_rules.h"

namespace {

namespace sm = nevr_combat::shared_magazine;

constexpr std::uint64_t kDet = 0xc8e8d0b1a894e7feULL;
constexpr std::uint64_t kNotDot = (std::uint64_t{0xdeadbeef} << 32) | (sm::kDot & 0xffffffffULL);
constexpr std::uint32_t kExecutorRva = 0x11F00;
constexpr std::uint32_t kConditionTwinRva = 0x22230;
constexpr std::uint64_t kNodeId = 0x849d6789ULL;
constexpr std::size_t kPinnedLength = 0x39;
constexpr std::size_t kMovR8Offset = 0x2f;  // `49 b8 <imm64>` inside the pinned bytes
constexpr std::size_t kMovR8Imm = 2;
constexpr std::uint8_t kRexWb = 0x49;
constexpr std::uint8_t kMovR8Opcode = 0xb8;
constexpr std::size_t kHeadLength = 10;     // mov r11, rsp; sub rsp, 0x58; mov rax, [rcx]
constexpr std::uint8_t kHead[kHeadLength] = {0x4c, 0x8b, 0xdc, 0x48, 0x83, 0xec, 0x58, 0x48, 0x8b, 0x01};

TEST(SharedMagazineFrisbeeDisable, ADotOrADroneWhoseTypeWasReadSkipsTheNode) {
  EXPECT_TRUE(sm::SkipsFrisbeeDisable(true, sm::kDot));
  EXPECT_TRUE(sm::SkipsFrisbeeDisable(true, sm::kDrone));
}

TEST(SharedMagazineFrisbeeDisable, EveryOtherTypeRunsTheStockExecutor) {
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, sm::kArc));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, kDet));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, kNotDot)) << "the type is compared as the qword it is";
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, 0));
}

TEST(SharedMagazineFrisbeeDisable, ATypeThatWasNotReadRunsTheStockExecutor) {
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(false, sm::kDot));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(false, sm::kDrone));
}

TEST(SharedMagazineFrisbeeDisable, TheSkipReturnsWhatAStockSuccessReturns) {
  EXPECT_EQ(sm::kNodeDone, 0u) << "resolve_next_node(849d6789, 0) is the chain's end (0x1849d6789)";
  EXPECT_EQ(sm::kFrisbeeDisableNode, kNodeId);
}

TEST(SharedMagazineFrisbeeDisable, TheRowsAreWhereTheDisassemblyPutThem) {
  EXPECT_EQ(sm::kFrisbeeDisableRva, kExecutorRva);
  EXPECT_EQ(sm::kExplodedConditionRva, kConditionTwinRva);
  EXPECT_NE(sm::kExplodedConditionRva, sm::kConditionRva) << "one owner for each (script, RVA)";
}

TEST(SharedMagazineFrisbeeDisable, ThePinnedBytesNameTheComponentTheSkipIsFor) {
  ASSERT_EQ(sizeof sm::kFrisbeeDisablePrologue, kPinnedLength);
  EXPECT_EQ(0, std::memcmp(sm::kFrisbeeDisablePrologue, kHead, kHeadLength));
  EXPECT_EQ(sm::kFrisbeeDisablePrologue[kMovR8Offset], kRexWb);
  EXPECT_EQ(sm::kFrisbeeDisablePrologue[kMovR8Offset + 1], kMovR8Opcode);  // mov r8, imm64
  std::uint64_t imm = 0;
  std::memcpy(&imm, sm::kFrisbeeDisablePrologue + kMovR8Offset + kMovR8Imm, sizeof imm);
  EXPECT_EQ(imm, sm::kFrisbeeComponent);
}

}  // namespace
