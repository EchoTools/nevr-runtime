// Tests for the DOT trigger script's decisions (src/combat/dot_field/dot_trigger_rules.h): which events the dispatcher's original must
// never see, and the next node of a thread's transition. Each constant and each table row is compared with the stock file's
// (src/runtime/combat/dot_trigger.h), so one value has two homes and this test ties them. The header includes no Windows header: the
// host build runs this test.

#include "combat/dot_field/dot_trigger_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "runtime/combat/dot_trigger.h"

namespace dtr = nevr_combat::dot_field::dot_trigger;
namespace stock = nevr_combat::dot_trigger;

namespace {

constexpr std::uint64_t kUnrelatedEvent = 0x1122334455667788ULL;
constexpr std::uint64_t kUnrelatedNode = 0x12345678ULL;
constexpr std::uint64_t kUnrelatedStock = 0x0badc0deULL;
constexpr std::uint64_t kNoEventValue = 0;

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
  EXPECT_EQ(dtr::kReleaseTriggerNode, stock::kReleaseTriggerNode);
  EXPECT_EQ(dtr::kRows[0].next, dtr::kStop);
  EXPECT_EQ(dtr::kRows[dtr::kRowCount - 1].next, dtr::kReleaseTriggerNode);
}

// ---- the constants and the stock file -----------------------------------------------------------------------------------------

TEST(DotTriggerConstants, AgreeWithTheStockFile) {
  EXPECT_EQ(dtr::kOnSpawnedRemote, stock::kOnSpawnedRemote);
  EXPECT_EQ(dtr::kOnDeposited, stock::kOnDeposited);
  EXPECT_EQ(dtr::kOnTypeChanged, stock::kOnTypeChanged);
  EXPECT_EQ(dtr::kNoEvent, stock::kNoEvent);
  EXPECT_EQ(dtr::kStop, stock::kStop);
  EXPECT_EQ(dtr::kReleaseTriggerNode, stock::kReleaseTriggerNode);
  ASSERT_EQ(dtr::kRowCount, stock::kRowCount);
  for (std::size_t i = 0; i < dtr::kRowCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(dtr::kRows[i].node, stock::kRows[i].node);
    EXPECT_EQ(dtr::kRows[i].event, stock::kRows[i].event);
    EXPECT_EQ(dtr::kRows[i].next, stock::kRows[i].next);
    EXPECT_EQ(dtr::kRows[i].zero_event_too, stock::kRows[i].zero_event_too);
  }
}

}  // namespace
