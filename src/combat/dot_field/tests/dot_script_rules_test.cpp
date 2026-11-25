// Tests for the DOT FIELD script's decisions (src/combat/dot_field/dot_script_rules.h): the event a PlaySound node plays, the next
// node, and the argument block of a scene-set node. Each constant is compared with the stock file's (src/runtime/combat/dot_script.h),
// so one value has two homes and this test ties them. The header includes no Windows header: the host build runs this test.

#include "combat/dot_field/dot_script_rules.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "runtime/combat/dot_script.h"

namespace dds = nevr_combat::dot_field::dot_script;
namespace stock = nevr_combat::dot_script;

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

// ---- the constants and the stock file --------------------------------------------------------------------------------------------

TEST(DotScriptConstants, AgreeWithTheStockFile) {
  EXPECT_EQ(dds::kFieldOnEvent, stock::kFieldOnEvent);
  EXPECT_EQ(dds::kStunActivate, stock::kStunActivate);
  EXPECT_EQ(dds::kFieldStopEvent, stock::kFieldStopEvent);
  EXPECT_EQ(dds::kStunStop, stock::kStunStop);
  EXPECT_EQ(dds::kSetupNode, stock::kSetupNode);
  EXPECT_EQ(dds::kFirstSceneSetNode, stock::kFirstSceneSetNode);
  EXPECT_EQ(dds::kAfterSceneSetNodes, stock::kAfterSceneSetNodes);
  EXPECT_EQ(dds::kHideNode, stock::kHideNode);
  EXPECT_EQ(dds::kHideStockNext, stock::kHideStockNext);
  EXPECT_EQ(dds::kSoundStop, stock::kSoundStop);
  EXPECT_EQ(dds::kSoundNode, stock::kSoundNode);
  EXPECT_EQ(dds::kSoundStartNext, stock::kSoundStartNext);
  EXPECT_EQ(dds::kShowNode, stock::kShowNode);
  EXPECT_EQ(dds::kShowStockNext, stock::kShowStockNext);
  EXPECT_EQ(dds::kChainEnd, stock::kChainEnd);
  EXPECT_EQ(dds::kFieldComponent, stock::kFieldComponent);
  EXPECT_EQ(dds::kArcScene, stock::kArcScene);
  EXPECT_EQ(dds::kBlockSize, stock::kBlockSize);
  EXPECT_EQ(dds::kBlockComponent, stock::kBlockComponent);
  EXPECT_EQ(dds::kBlockScene, stock::kBlockScene);
  EXPECT_EQ(dds::kBlockFlag, stock::kBlockFlag);
  EXPECT_EQ(dds::kBlockTail, stock::kBlockTail);
  EXPECT_EQ(dds::kBlockTailValue, stock::kBlockTailValue);
  EXPECT_EQ(dds::kContextFirst, stock::kContextFirst);
  EXPECT_EQ(kContextWords, std::size(stock::kBlockContextValues));
  EXPECT_TRUE(std::equal(std::begin(dds::kBlockContextValues), std::end(dds::kBlockContextValues),
                         std::begin(stock::kBlockContextValues)));
}

}  // namespace
