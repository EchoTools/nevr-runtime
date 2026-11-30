// Tests for the decision of the equipment station's icon grids (src/combat/station/station_cells_rules.h): which count a gear type's
// grid is laid out with, which cells go off the canvas, and the counts the owner of the tac mod list publishes (CellCounts). The hooks
// that read them and the constants they install are the binding test's (station_cells_binding_test.cpp).
#include <gtest/gtest.h>

#include <cstdint>

#include "combat/station/station_cells_rules.h"

namespace {

namespace rules = nevr_combat::station_cells_rules;

constexpr std::int32_t kStock = 7;     // the game's own count for a grid
constexpr std::int32_t kMaxIcons = 12;  // the script's max_icons
constexpr std::uint8_t kPublishedFirst = 2;   // gear type 0's published count
constexpr std::uint8_t kUnpublished = 0;      // gear type 1: nothing published
constexpr std::uint8_t kPublishedThird = 5;   // gear type 2's published count
constexpr std::int32_t kTypeZero = 0;
constexpr std::int32_t kTypeOne = 1;
constexpr std::int32_t kTypeTwo = 2;
constexpr std::int32_t kTypeBelow = -1;
constexpr std::int32_t kCellFirst = 0;
constexpr std::int32_t kCellInside = 1;
constexpr std::int32_t kCellAtCount = 2;  // type 0's published count: the first cell past it
constexpr std::int32_t kCellPastCount = 3;
constexpr std::int32_t kCellFarOut = 5;

TEST(StationCellsRules, PublishedIsTheCountOfEachGearType) {
  volatile std::uint8_t counts[] = {kPublishedFirst, kUnpublished, kPublishedThird};
  EXPECT_EQ(rules::Published(counts, kTypeZero), kPublishedFirst);
  EXPECT_EQ(rules::Published(counts, kTypeOne), kUnpublished);
  EXPECT_EQ(rules::Published(counts, kTypeTwo), kPublishedThird);
}

TEST(StationCellsRules, PublishedIsZeroWithoutCountsOrForNoGearType) {
  volatile std::uint8_t counts[] = {kPublishedFirst, kUnpublished, kPublishedThird};
  EXPECT_EQ(rules::Published(nullptr, kTypeZero), 0);
  EXPECT_EQ(rules::Published(counts, kTypeBelow), 0);
  EXPECT_EQ(rules::Published(counts, rules::kGearTypes), 0) << "a type past the last gear type reads no count";
}

TEST(StationCellsRules, CountIsMaxIconsForAPublishedTypeAndTheStockCountOtherwise) {
  volatile std::uint8_t counts[] = {kPublishedFirst, kUnpublished, kPublishedThird};
  EXPECT_EQ(rules::Count(kStock, kMaxIcons, kTypeZero, counts), kMaxIcons);
  EXPECT_EQ(rules::Count(kStock, kMaxIcons, kTypeTwo, counts), kMaxIcons);
  EXPECT_EQ(rules::Count(kStock, kMaxIcons, kTypeOne, counts), kStock) << "an unpublished type keeps the stock layout";
  EXPECT_EQ(rules::Count(kStock, kMaxIcons, kTypeZero, nullptr), kStock);
  EXPECT_EQ(rules::Count(kStock, kMaxIcons, rules::kGearTypes, counts), kStock);
}

TEST(StationCellsRules, ACellGoesOffTheCanvasAtOrPastItsPublishedCount) {
  volatile std::uint8_t counts[] = {kPublishedFirst, kUnpublished, kPublishedThird};
  EXPECT_FALSE(rules::OffCanvas(kTypeZero, kCellFirst, counts));
  EXPECT_FALSE(rules::OffCanvas(kTypeZero, kCellInside, counts));
  EXPECT_TRUE(rules::OffCanvas(kTypeZero, kCellAtCount, counts));
  EXPECT_TRUE(rules::OffCanvas(kTypeZero, kCellPastCount, counts));
}

TEST(StationCellsRules, NothingGoesOffTheCanvasWithoutAPublishedCountOrOutsideTheGearTypes) {
  volatile std::uint8_t counts[] = {kPublishedFirst, kUnpublished, kPublishedThird};
  EXPECT_FALSE(rules::OffCanvas(kTypeOne, kCellFarOut, counts)) << "an unpublished type's cells keep their places";
  EXPECT_FALSE(rules::OffCanvas(kTypeZero, kCellFarOut, nullptr));
  EXPECT_FALSE(rules::OffCanvas(rules::kGearTypes, kCellFarOut, counts));
  EXPECT_FALSE(rules::OffCanvas(kTypeBelow, kCellFarOut, counts));
}

// The counts are the component's own, one byte per gear type: Set publishes, Get and Data read, Reset forgets.
TEST(StationCellsCounts, ASetCountIsReadBackByItsTypeAndNoOther) {
  rules::CellCounts counts;
  counts.Set(kTypeOne, kPublishedThird);
  EXPECT_EQ(counts.Get(kTypeOne), kPublishedThird);
  EXPECT_EQ(counts.Get(kTypeZero), 0);
  EXPECT_EQ(counts.Get(kTypeTwo), 0);
  EXPECT_EQ(rules::Published(counts.Data(), kTypeOne), kPublishedThird) << "the decision reads what was set";
}

TEST(StationCellsCounts, ATypeThatIsNotAStationGearTypeIsNeitherSetNorRead) {
  rules::CellCounts counts;
  counts.Set(kTypeBelow, kPublishedFirst);
  counts.Set(rules::kGearTypes, kPublishedFirst);
  EXPECT_EQ(counts.Get(kTypeBelow), 0);
  EXPECT_EQ(counts.Get(rules::kGearTypes), 0);
  for (std::int32_t type = 0; type < rules::kGearTypes; ++type) EXPECT_EQ(counts.Get(type), 0) << "no real type was written";
}

TEST(StationCellsCounts, ResetForgetsEveryPublishedCount) {
  rules::CellCounts counts;
  counts.Set(kTypeZero, kPublishedFirst);
  counts.Set(kTypeTwo, kPublishedThird);
  counts.Reset();
  for (std::int32_t type = 0; type < rules::kGearTypes; ++type) EXPECT_EQ(counts.Get(type), 0) << "type " << type;
}

TEST(StationCellsCounts, TheGameHasOneSetOfCounts) {
  rules::GameCellCounts().Reset();
  rules::GameCellCounts().Set(kTypeTwo, kPublishedThird);
  EXPECT_EQ(rules::GameCellCounts().Get(kTypeTwo), kPublishedThird);
  EXPECT_EQ(&rules::GameCellCounts(), &rules::GameCellCounts());
  rules::GameCellCounts().Reset();
}

}  // namespace
