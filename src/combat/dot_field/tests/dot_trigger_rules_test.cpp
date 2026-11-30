// Tests for the DOT trigger script's decisions (src/combat/dot_field/dot_trigger_rules.h): which events the dispatcher's original must
// never see, and the next node of a thread's transition. Each constant and each table row is pinned to the value the shipped
// detonator script and its rewires have (the literals below). The header includes no Windows header: the host build runs this test.

#include "combat/dot_field/dot_trigger_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "nevr/symbol_hash.h"

namespace dtr = nevr_combat::dot_field::dot_trigger;

namespace {

constexpr std::uint64_t kUnrelatedEvent = 0x1122334455667788ULL;
constexpr std::uint64_t kUnrelatedNode = 0x12345678ULL;
constexpr std::uint64_t kUnrelatedStock = 0x0badc0deULL;
constexpr std::uint64_t kNoEventValue = 0;
constexpr std::uint64_t kWantReleaseTriggerNode = 0x5a04a5e5ULL;

// ---- the events -----------------------------------------------------------------------------------------------------------------

TEST(DotTriggerEvents, TheThreeTriggerEventsAreTriggersAndNothingElseIs) {
  EXPECT_TRUE(dtr::IsTriggerEvent(dtr::kOnSpawnedRemote));
  EXPECT_TRUE(dtr::IsTriggerEvent(dtr::kOnDeposited));
  EXPECT_TRUE(dtr::IsTriggerEvent(dtr::kOnTypeChanged));
  EXPECT_FALSE(dtr::IsTriggerEvent(kNoEventValue));
  EXPECT_FALSE(dtr::IsTriggerEvent(dtr::kNoEvent));
  EXPECT_FALSE(dtr::IsTriggerEvent(kUnrelatedEvent));
}

TEST(DotTriggerEvents, TheTriggerEventsAreDistinct) {
  EXPECT_NE(dtr::kOnSpawnedRemote, dtr::kOnDeposited);
  EXPECT_NE(dtr::kOnSpawnedRemote, dtr::kOnTypeChanged);
  EXPECT_NE(dtr::kOnDeposited, dtr::kOnTypeChanged);
}

TEST(DotTriggerEvents, TheOriginalIsGivenTheNoEventForEachTriggerAndEveryOtherEventUnchanged) {
  EXPECT_EQ(dtr::EventForOriginal(dtr::kOnSpawnedRemote), dtr::kNoEvent);
  EXPECT_EQ(dtr::EventForOriginal(dtr::kOnDeposited), dtr::kNoEvent);
  EXPECT_EQ(dtr::EventForOriginal(dtr::kOnTypeChanged), dtr::kNoEvent);
  EXPECT_EQ(dtr::EventForOriginal(dtr::kNoEvent), dtr::kNoEvent) << "the no-event is not a trigger, so it passes unchanged";
  EXPECT_EQ(dtr::EventForOriginal(kNoEventValue), kNoEventValue);
  EXPECT_EQ(dtr::EventForOriginal(kUnrelatedEvent), kUnrelatedEvent);
}

// ---- the next node --------------------------------------------------------------------------------------------------------------

TEST(DotTriggerNextNode, EachRowAnswersItsOwnNodeAndEvent) {
  for (std::size_t i = 0; i < dtr::kRowCount; ++i) {
    SCOPED_TRACE(i);
    const dtr::Row& row = dtr::kRows[i];
    EXPECT_EQ(dtr::NextNode(row.node, row.event, kUnrelatedStock), row.next);
  }
}

TEST(DotTriggerNextNode, ARowWithZeroEventTooAlsoAnswersEventZeroAndOtherRowsDoNot) {
  for (std::size_t i = 0; i < dtr::kRowCount; ++i) {
    SCOPED_TRACE(i);
    const dtr::Row& row = dtr::kRows[i];
    const std::uint64_t expected = row.zero_event_too ? row.next : kUnrelatedStock;
    EXPECT_EQ(dtr::NextNode(row.node, kNoEventValue, kUnrelatedStock), expected);
  }
}

TEST(DotTriggerNextNode, NoRowAnswersAnotherNodeOrAnotherEvent) {
  for (std::size_t i = 0; i < dtr::kRowCount; ++i) {
    SCOPED_TRACE(i);
    const dtr::Row& row = dtr::kRows[i];
    EXPECT_EQ(dtr::NextNode(kUnrelatedNode, row.event, kUnrelatedStock), kUnrelatedStock);
    EXPECT_EQ(dtr::NextNode(row.node, kUnrelatedEvent, kUnrelatedStock), kUnrelatedStock);
  }
}

TEST(DotTriggerNextNode, AnEndingRowReturnsTheChainEndAndAReleaseRowTheReleaseNode) {
  EXPECT_EQ(dtr::kStop, ~std::uint64_t{0});
  EXPECT_EQ(dtr::kReleaseTriggerNode, kWantReleaseTriggerNode);
  EXPECT_EQ(dtr::kRows[0].next, dtr::kStop);
  EXPECT_EQ(dtr::kRows[dtr::kRowCount - 1].next, dtr::kReleaseTriggerNode);
}

// ---- the constants and the game's values --------------------------------------------------------------------------------------

// The values of the shipped detonator script and of Cat's rewires, written out here so one change of a constant or of a table row in
// the header fails this test.
constexpr std::uint64_t kWantOnSpawnedRemote = 0x0360ce7dfc51dd43ULL;
constexpr std::uint64_t kWantOnDeposited = 0x088725a83299f252ULL;
constexpr std::uint64_t kWantOnTypeChanged = 0x71b428190a37733eULL;
constexpr std::uint64_t kWantStop = ~std::uint64_t{0};
constexpr std::size_t kWantRowCount = 6;
constexpr dtr::Row kWantRows[kWantRowCount] = {
    {0x75014b69ULL, 0x33f5911416f09172ULL, kWantStop, true},
    {0xf8ab569bULL, 0x33f5911416f09172ULL, kWantStop, true},
    {0x8935bc5bULL, 0x56ccd1bd99a59d3bULL, kWantStop, true},
    {0xb0c42820ULL, 0xe32dc7dfd49f50a9ULL, kWantReleaseTriggerNode, false},
    {0xb0c42820ULL, 0x33f5841b26fb8162ULL, kWantReleaseTriggerNode, false},
    {0xb61a3584ULL, 0x71b428190a37733eULL, kWantReleaseTriggerNode, false},
};

TEST(DotTriggerConstants, AreTheValuesTheShippedScriptHas) {
  EXPECT_EQ(dtr::kOnSpawnedRemote, kWantOnSpawnedRemote);
  EXPECT_EQ(dtr::kOnDeposited, kWantOnDeposited);
  EXPECT_EQ(dtr::kOnTypeChanged, kWantOnTypeChanged);
  EXPECT_EQ(dtr::kNoEvent, EchoVR::CSymbol64Hash("nevr_dot_trigger_no_event"));
  EXPECT_EQ(dtr::kStop, kWantStop);
  EXPECT_EQ(dtr::kReleaseTriggerNode, kWantReleaseTriggerNode);
  ASSERT_EQ(dtr::kRowCount, kWantRowCount);
  for (std::size_t i = 0; i < dtr::kRowCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(dtr::kRows[i].node, kWantRows[i].node);
    EXPECT_EQ(dtr::kRows[i].event, kWantRows[i].event);
    EXPECT_EQ(dtr::kRows[i].next, kWantRows[i].next);
    EXPECT_EQ(dtr::kRows[i].zero_event_too, kWantRows[i].zero_event_too);
  }
}

}  // namespace
