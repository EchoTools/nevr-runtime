// Tests for combat/station/setalpha_targets.h: the pin is held to the bytes it was read from. The 28 bytes are the ReVault read of
// echovr.exe at 0x14037b2d0 (revault_read_memory and revault_disassemble, FACT). Each instruction boundary is checked against the
// instruction sizes, and the VeilNet head that veilnet.cpp compares is checked as a prefix of the pin. The VeilNet copy is a literal
// here, not a machine tie: a change in either file alone fails one of the cases below.
#include "combat/station/setalpha_targets.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace ns = nevr_combat_station;

namespace {

constexpr std::uintptr_t kReadImageBase = 0x140000000;   // echovr.exe's ImageBase, as ReVault reads it
constexpr std::uintptr_t kReadSetAlphaVa = 0x14037B2D0;  // the VA ReVault reads the function at
constexpr std::size_t kReadPrologueSize = 28;
constexpr std::size_t kFirstInstructionOffset = 0;
constexpr std::size_t kVeilNetHeadLength = 7;
constexpr std::size_t kOpcodePairSize = 2;
constexpr std::size_t kInstructionCount = 7;

// The bytes ReVault read at 0x14037b2d0, 28 of the 32 read (revault_read_memory), as a literal.
constexpr std::uint8_t kReadBytes[kReadPrologueSize] = {
    0x48, 0x83, 0xec, 0x58, 0x48, 0x8d, 0x05, 0x6c, 0x65, 0x37, 0x01, 0x0f, 0x29, 0x74, 0x24, 0x40,
    0x48, 0x83, 0xe0, 0xf8, 0x0f, 0x28, 0xf3, 0x4c, 0x3b, 0x00, 0x75, 0x38,
};

// The first two bytes of each instruction, from the decode (sub, lea, movaps store, and, movaps load, cmp, jnz).
constexpr std::uint8_t kOpcodePairs[kInstructionCount][kOpcodePairSize] = {
    {0x48, 0x83}, {0x48, 0x8d}, {0x0f, 0x29}, {0x48, 0x83}, {0x0f, 0x28}, {0x4c, 0x3b}, {0x75, 0x38},
};

// veilnet.cpp's kSetAlphaHead, copied: the bytes that file compares before it detours the function.
constexpr std::uint8_t kVeilNetHead[kVeilNetHeadLength] = {0x48, 0x83, 0xec, 0x58, 0x48, 0x8d, 0x05};

}  // namespace

TEST(SetAlphaTargets, VaIsTheImageBasePlusTheRvaReadFromTheBinary) {
  EXPECT_EQ(ns::kSetAlphaVa, kReadSetAlphaVa);
  EXPECT_EQ(ns::kSetAlphaVa, kReadImageBase + ns::kSetAlphaRva);
}

TEST(SetAlphaTargets, PrologueIsTheBytesReadAtTheVa) {
  ASSERT_EQ(ns::kSetAlphaPrologueSize, kReadPrologueSize);
  EXPECT_TRUE(std::equal(ns::kSetAlphaPrologue.begin(), ns::kSetAlphaPrologue.end(), std::begin(kReadBytes)));
}

TEST(SetAlphaTargets, PrologueSizesSumToItsLength) {
  std::size_t total = 0;
  for (const std::size_t size : ns::kSetAlphaInstructionSizes) total += size;
  EXPECT_EQ(total, ns::kSetAlphaPrologueSize);
}

TEST(SetAlphaTargets, EachBoundaryIsTheEndOfTheInstructionsBefore) {
  std::size_t expected = kFirstInstructionOffset;
  for (std::size_t i = 0; i < kInstructionCount; ++i) {
    EXPECT_EQ(ns::kSetAlphaBoundaries[i], expected) << "instruction " << i;
    expected += ns::kSetAlphaInstructionSizes[i];
  }
}

TEST(SetAlphaTargets, EachInstructionStartsWithItsOpcodeBytes) {
  for (std::size_t i = 0; i < kInstructionCount; ++i) {
    const std::size_t at = ns::kSetAlphaBoundaries[i];
    EXPECT_EQ(ns::kSetAlphaPrologue[at], kOpcodePairs[i][0]) << "instruction " << i;
    EXPECT_EQ(ns::kSetAlphaPrologue[at + 1], kOpcodePairs[i][1]) << "instruction " << i;
  }
}

TEST(SetAlphaTargets, VeilNetHeadIsAPrefixOfThePin) {
  ASSERT_EQ(ns::kVeilNetHeadSize, kVeilNetHeadLength);
  EXPECT_TRUE(std::equal(std::begin(kVeilNetHead), std::end(kVeilNetHead), ns::kSetAlphaPrologue.begin()));
}
