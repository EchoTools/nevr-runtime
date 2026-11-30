// Tests for the DOT FIELD script's decisions (src/combat/dot_field/dot_script_rules.h): the event a PlaySound node plays, the next
// node, and the argument block of a scene-set node. Each constant is pinned to the value the shipped script has (the literals below,
// read from the script DLL as dot_script_rules.h's item list says). The header includes no Windows header: the host build runs
// this test.

#include "combat/dot_field/dot_script_rules.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace dds = nevr_combat::dot_field::dot_script;

namespace {

// ---- named values -----------------------------------------------------------------------------------------------------------------
constexpr std::uint32_t kUnrelatedEvent = 0x12345678;
constexpr std::uint64_t kUnrelatedNode = 0x12345678ULL;
constexpr std::uint64_t kUnrelatedNext = 0x12345ULL;
constexpr std::uint64_t kSceneValue = 0x0102030405060708ULL;
constexpr std::size_t kHighWordShift = 32;
constexpr std::uint64_t kHighWordBit = std::uint64_t{1} << kHighWordShift;
constexpr std::uint16_t kFlagOn = 1;
constexpr std::uint16_t kFlagOff = 0;
constexpr std::uint16_t kFlagAllBits = 0xFFFF;
constexpr std::size_t kBitsPerByte = 8;
constexpr std::size_t kWordBytes = sizeof(std::uint64_t);
constexpr std::size_t kFlagBytes = sizeof(std::uint16_t);
constexpr std::size_t kFlagBits = kFlagBytes * kBitsPerByte;
constexpr std::size_t kSceneBits = kWordBytes * kBitsPerByte;
constexpr std::size_t kContextWords = std::size(dds::kBlockContextValues);
constexpr std::size_t kContextBytes = dds::kContextFirst + kContextWords * kWordBytes;
constexpr std::uint8_t kSentinel = 0xA5;
// The three context values, distinct in every byte, so a swapped or shifted one fails the block compare.
constexpr std::uint64_t kContextValue0 = 0x1111111111111111ULL;
constexpr std::uint64_t kContextValue1 = 0x2222222222222222ULL;
constexpr std::uint64_t kContextValue2 = 0x3333333333333333ULL;
constexpr std::array<std::uint64_t, kContextWords> kContextValues = {kContextValue0, kContextValue1, kContextValue2};

// ---- byte helpers: the block is read and written as the game lays it out, little endian ------------------------------------------
template <typename T>
void Put(std::uint8_t* at, T value) {
  std::memcpy(at, &value, sizeof value);
}

template <typename T>
T Get(const std::uint8_t* at) {
  T value{};
  std::memcpy(&value, at, sizeof value);
  return value;
}

// ---- the event ----------------------------------------------------------------------------------------------------------------

TEST(DotScriptEvent, TheFieldsTwoEventsArePlayedAsTheStunsTwoAndOtherEventsPassThrough) {
  EXPECT_EQ(dds::Event(dds::kFieldOnEvent), dds::kStunActivate);
  EXPECT_EQ(dds::Event(dds::kFieldStopEvent), dds::kStunStop);
  EXPECT_EQ(dds::Event(dds::kStunActivate), dds::kStunActivate) << "the stun's own event is the game's";
  EXPECT_EQ(dds::Event(dds::kStunStop), dds::kStunStop) << "the stun's own stop is the game's";
  EXPECT_EQ(dds::Event(kUnrelatedEvent), kUnrelatedEvent);
  EXPECT_EQ(dds::Event(0), 0u);
}

TEST(DotScriptEvent, TheFourEventsAreDistinct) {
  // Values that could be swapped have distinct constants (the field pair and the stun pair are not equal to each other).
  EXPECT_NE(dds::kFieldOnEvent, dds::kFieldStopEvent);
  EXPECT_NE(dds::kStunActivate, dds::kStunStop);
  EXPECT_NE(dds::kFieldOnEvent, dds::kStunActivate);
  EXPECT_NE(dds::kFieldStopEvent, dds::kStunStop);
}

// ---- the next node ------------------------------------------------------------------------------------------------------------

struct NextCase {
  const char* label;
  std::uint64_t node;
  std::uint64_t stock;
  std::uint64_t expected;
};

constexpr NextCase kNextCases[] = {
    {"setup node, its first scene-set result: past the three", dds::kSetupNode, dds::kFirstSceneSetNode, dds::kAfterSceneSetNodes},
    {"setup node, another result: the game's", dds::kSetupNode, kUnrelatedNext, kUnrelatedNext},
    {"another node, the setup's result: the game's", kUnrelatedNode, dds::kFirstSceneSetNode, dds::kFirstSceneSetNode},
    {"the setup result with its high word set: the game's", dds::kSetupNode, dds::kFirstSceneSetNode | kHighWordBit,
     dds::kFirstSceneSetNode | kHighWordBit},
    {"hide node, its stock result: the sound stop", dds::kHideNode, dds::kHideStockNext, dds::kSoundStop},
    {"hide node, another result: the game's", dds::kHideNode, kUnrelatedNext, kUnrelatedNext},
    {"another node, the hide's stock result: the game's", kUnrelatedNode, dds::kHideStockNext, dds::kHideStockNext},
    {"field sound node, its start: the show node", dds::kSoundNode, dds::kSoundStartNext, dds::kShowNode},
    {"field sound node, another result: the game's", dds::kSoundNode, kUnrelatedNext, kUnrelatedNext},
    {"show node, its end: the chain ends", dds::kShowNode, dds::kShowStockNext, dds::kChainEnd},
    {"show node, another result: the game's", dds::kShowNode, kUnrelatedNext, kUnrelatedNext},
};

TEST(DotScriptNextNode, EachRuleAnswersItsOwnNodeAndStockResultAndNothingElse) {
  for (const NextCase& c : kNextCases) {
    SCOPED_TRACE(c.label);
    EXPECT_EQ(dds::NextNode(c.node, c.stock), c.expected);
  }
}

// ---- the argument block -------------------------------------------------------------------------------------------------------

// The block a scene-set node passes, written out from the layout the stock file names, not from the rules' own code.
std::array<std::uint8_t, dds::kBlockSize> ExpectedBlock(std::uint64_t scene, std::uint16_t flag) {
  std::array<std::uint8_t, dds::kBlockSize> block{};
  for (std::size_t i = 0; i < kContextWords; ++i) Put(block.data() + dds::kBlockContextValues[i], kContextValues[i]);
  Put(block.data() + dds::kBlockComponent, dds::kFieldComponent);
  Put(block.data() + dds::kBlockScene, scene);
  Put(block.data() + dds::kBlockFlag, flag);
  Put(block.data() + dds::kBlockTail, dds::kBlockTailValue);
  return block;
}

std::array<std::uint8_t, kContextBytes> MakeContext() {
  std::array<std::uint8_t, kContextBytes> context{};
  for (std::size_t i = 0; i < kContextWords; ++i) Put(context.data() + dds::kContextFirst + i * kWordBytes, kContextValues[i]);
  return context;
}

TEST(DotScriptBlock, FillsEveryFieldFromTheContextAndTheScene) {
  const auto context = MakeContext();
  std::array<std::uint8_t, dds::kBlockSize> block{};
  block.fill(kSentinel);
  dds::FillSceneSetBlock(block.data(), context.data(), kSceneValue, kFlagOn);
  EXPECT_EQ(block, ExpectedBlock(kSceneValue, kFlagOn));
}

TEST(DotScriptBlock, FlagIsASixteenBitWordAtEveryBitAndAllBits) {
  const auto context = MakeContext();
  for (std::size_t bit = 0; bit < kFlagBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto flag = static_cast<std::uint16_t>(std::uint16_t{1} << bit);
    std::array<std::uint8_t, dds::kBlockSize> block{};
    block.fill(kSentinel);
    dds::FillSceneSetBlock(block.data(), context.data(), kSceneValue, flag);
    EXPECT_EQ(Get<std::uint16_t>(block.data() + dds::kBlockFlag), flag);
  }
  std::array<std::uint8_t, dds::kBlockSize> block{};
  dds::FillSceneSetBlock(block.data(), context.data(), kSceneValue, kFlagAllBits);
  EXPECT_EQ(Get<std::uint16_t>(block.data() + dds::kBlockFlag), kFlagAllBits);
  dds::FillSceneSetBlock(block.data(), context.data(), kSceneValue, kFlagOff);
  EXPECT_EQ(Get<std::uint16_t>(block.data() + dds::kBlockFlag), kFlagOff);
}

TEST(DotScriptBlock, TheSceneIsAWordAtEveryBit) {
  const auto context = MakeContext();
  for (std::size_t bit = 0; bit < kSceneBits; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint64_t scene = std::uint64_t{1} << bit;
    std::array<std::uint8_t, dds::kBlockSize> block{};
    block.fill(kSentinel);
    dds::FillSceneSetBlock(block.data(), context.data(), scene, kFlagOn);
    EXPECT_EQ(Get<std::uint64_t>(block.data() + dds::kBlockScene), scene);
  }
}

TEST(DotScriptBlock, TheTailIsTheStockDwordAndTheComponentIsTheFieldsHash) {
  std::array<std::uint8_t, dds::kBlockSize> block{};
  const auto context = MakeContext();
  dds::FillSceneSetBlock(block.data(), context.data(), kSceneValue, kFlagOff);
  EXPECT_EQ(Get<std::uint32_t>(block.data() + dds::kBlockTail), dds::kBlockTailValue);
  EXPECT_EQ(Get<std::uint64_t>(block.data() + dds::kBlockComponent), dds::kFieldComponent);
}

// ---- the constants and the game's values ---------------------------------------------------------------------------------------------

// The values the shipped script DLL (97d0806e6ea89130) and the stun grenade's sound events have, written out here so one change of
// a constant in the header fails this test.
constexpr std::uint32_t kWantFieldOnEvent = 0xF7C92B80;
constexpr std::uint32_t kWantStunActivate = 0x5B47A1CD;
constexpr std::uint32_t kWantFieldStopEvent = 0xC9CD3996;
constexpr std::uint32_t kWantStunStop = 0xBDE3209D;
constexpr std::uint64_t kWantSetupNode = 0x393f4adaULL;
constexpr std::uint64_t kWantFirstSceneSetNode = 0x9507dc91ULL;
constexpr std::uint64_t kWantAfterSceneSetNodes = 0x013166c6ULL;
constexpr std::uint64_t kWantHideNode = 0x69412c20ULL;
constexpr std::uint64_t kWantHideStockNext = 0x169412c20ULL;
constexpr std::uint64_t kWantSoundStop = 0x5FEFE254ULL;
constexpr std::uint64_t kWantSoundNode = 0xf2a71917ULL;
constexpr std::uint64_t kWantSoundStartNext = 0x1f2a71917ULL;
constexpr std::uint64_t kWantShowNode = 0x9507dc91ULL;
constexpr std::uint64_t kWantShowStockNext = 0xcd089ec5ULL;
constexpr std::uint64_t kWantChainEnd = ~std::uint64_t{0};
constexpr std::uint64_t kWantFieldComponent = 0x51b9f7653ecac7cbULL;
constexpr std::uint64_t kWantArcScene = 0x0c8dd23bd40ba0c4ULL;
constexpr std::size_t kWantBlockSize = 0x40;
constexpr std::size_t kWantBlockComponent = 0x20;
constexpr std::size_t kWantBlockScene = 0x28;
constexpr std::size_t kWantBlockFlag = 0x34;
constexpr std::size_t kWantBlockTail = 0x38;
constexpr std::uint32_t kWantBlockTailValue = 0xFF;
constexpr std::size_t kWantContextFirst = 0xB0;
constexpr std::size_t kWantBlockContextValues[] = {0x08, 0x10, 0x18};

TEST(DotScriptConstants, AreTheValuesTheShippedScriptHas) {
  EXPECT_EQ(dds::kFieldOnEvent, kWantFieldOnEvent);
  EXPECT_EQ(dds::kStunActivate, kWantStunActivate);
  EXPECT_EQ(dds::kFieldStopEvent, kWantFieldStopEvent);
  EXPECT_EQ(dds::kStunStop, kWantStunStop);
  EXPECT_EQ(dds::kSetupNode, kWantSetupNode);
  EXPECT_EQ(dds::kFirstSceneSetNode, kWantFirstSceneSetNode);
  EXPECT_EQ(dds::kAfterSceneSetNodes, kWantAfterSceneSetNodes);
  EXPECT_EQ(dds::kHideNode, kWantHideNode);
  EXPECT_EQ(dds::kHideStockNext, kWantHideStockNext);
  EXPECT_EQ(dds::kSoundStop, kWantSoundStop);
  EXPECT_EQ(dds::kSoundNode, kWantSoundNode);
  EXPECT_EQ(dds::kSoundStartNext, kWantSoundStartNext);
  EXPECT_EQ(dds::kShowNode, kWantShowNode);
  EXPECT_EQ(dds::kShowStockNext, kWantShowStockNext);
  EXPECT_EQ(dds::kChainEnd, kWantChainEnd);
  EXPECT_EQ(dds::kFieldComponent, kWantFieldComponent);
  EXPECT_EQ(dds::kArcScene, kWantArcScene);
  EXPECT_EQ(dds::kBlockSize, kWantBlockSize);
  EXPECT_EQ(dds::kBlockComponent, kWantBlockComponent);
  EXPECT_EQ(dds::kBlockScene, kWantBlockScene);
  EXPECT_EQ(dds::kBlockFlag, kWantBlockFlag);
  EXPECT_EQ(dds::kBlockTail, kWantBlockTail);
  EXPECT_EQ(dds::kBlockTailValue, kWantBlockTailValue);
  EXPECT_EQ(dds::kContextFirst, kWantContextFirst);
  ASSERT_EQ(kContextWords, std::size(kWantBlockContextValues));
  EXPECT_TRUE(std::equal(std::begin(dds::kBlockContextValues), std::end(dds::kBlockContextValues),
                         std::begin(kWantBlockContextValues)));
}

}  // namespace
