// The B1 tac-mod scenario's per-pass records (runtime/combat/pass_records.h, #2876, the B1 tac-mod scenario spec items 2 and
// 7). The glue that reads the game's counters at each pass edge is veilnet.cpp's PassEdge, proven by a live run; these cases prove the
// counts, the selection and the two lines' text.
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

#include "runtime/combat/pass_records.h"

namespace {

namespace pr = nevr_combat::pass_records;

constexpr std::size_t kVeil = 0, kPoint = 1, kTeleport = 2, kOvercharge = 3;
constexpr std::uint64_t kSymSmoke = 0xe32dc7c9d4804fb5ull;  // UMBRAL VEIL (veilnet.cpp TacMod)
constexpr std::uint64_t kSymPoint = 0xe32dc7cad6864aa4ull;  // POINT
constexpr std::uint32_t kStartVeil = 7, kStartPoint = 40, kStartTeleport = 3, kStartOvercharge = 11, kStartSkips = 5;
constexpr std::uint32_t kTwoUses = 2, kThreeSkips = 3;
constexpr std::uint32_t kMax = std::numeric_limits<std::uint32_t>::max();

pr::Counters At(std::uint32_t v, std::uint32_t p, std::uint32_t t, std::uint32_t o, std::uint32_t skips, std::uint64_t sel) {
  pr::Counters c;
  c.uses = {v, p, t, o};
  c.skips = skips;
  c.selected = sel;
  return c;
}

const pr::Counters kStart = At(kStartVeil, kStartPoint, kStartTeleport, kStartOvercharge, kStartSkips, kSymSmoke);

TEST(PassRecords, NoChangeGivesZeroCountsAndTheSelection) {
  const pr::Record r = pr::Between(kStart, kStart);
  for (std::size_t k = 0; k < pr::kUseTypes; ++k) EXPECT_EQ(r.uses[k], 0u) << "type " << pr::kUseLetters[k];
  EXPECT_EQ(r.skipped, 0u);
  EXPECT_EQ(r.selected, kSymSmoke);
  EXPECT_EQ(pr::CountsText(r), "pass records: uses V=0 P=0 T=0 O=0 skipped=0");
}

TEST(PassRecords, ACounterThatMovedIsCountedFromThePassStart) {
  pr::Counters end = kStart;
  end.uses[kVeil] += kTwoUses;
  const pr::Record r = pr::Between(kStart, end);
  EXPECT_EQ(r.uses[kVeil], kTwoUses) << "the cumulative value is " << end.uses[kVeil];
  EXPECT_EQ(r.uses[kPoint], 0u);
  EXPECT_EQ(r.uses[kTeleport], 0u);
  EXPECT_EQ(r.uses[kOvercharge], 0u);
  EXPECT_EQ(pr::CountsText(r), "pass records: uses V=2 P=0 T=0 O=0 skipped=0");
}

TEST(PassRecords, TwoTypesInOnePassAndTheSkips) {
  pr::Counters end = kStart;
  end.uses[kPoint] += 1;
  end.uses[kOvercharge] += kTwoUses;
  end.skips += kThreeSkips;
  const pr::Record r = pr::Between(kStart, end);
  EXPECT_EQ(r.uses[kVeil], 0u);
  EXPECT_EQ(r.uses[kPoint], 1u);
  EXPECT_EQ(r.uses[kTeleport], 0u);
  EXPECT_EQ(r.uses[kOvercharge], kTwoUses);
  EXPECT_EQ(r.skipped, kThreeSkips) << "the cumulative value is " << end.skips;
  EXPECT_EQ(pr::CountsText(r), "pass records: uses V=0 P=1 T=0 O=2 skipped=3");
}

TEST(PassRecords, ACounterThatWrapsIsCountedRight) {
  const pr::Counters start = At(kMax, 0, 0, kMax, kMax, kSymSmoke);
  const pr::Counters end = At(1, 0, 0, 0, 0, kSymSmoke);  // veil: max -> 1 is two uses; overcharge and skips: max -> 0 is one
  const pr::Record r = pr::Between(start, end);
  EXPECT_EQ(r.uses[kVeil], kTwoUses);
  EXPECT_EQ(r.uses[kOvercharge], 1u);
  EXPECT_EQ(r.skipped, 1u);
}

TEST(PassRecords, TheSelectionIsTheOneAtThePassEnd) {
  pr::Counters end = kStart;
  end.selected = kSymPoint;
  EXPECT_EQ(pr::Between(kStart, end).selected, kSymPoint);
}

TEST(PassRecords, TheSelectionLineIsTheSpecsForm) {
  EXPECT_EQ(pr::SelectedText("UMBRAL VEIL (smoke)"), "selected: UMBRAL VEIL (smoke)");
}

TEST(PassRecords, APassGivesOneRecordBetweenItsEdges) {
  pr::Pass pass;
  EXPECT_FALSE(pass.End(kStart).has_value()) << "an end with no start writes no record";
  pass.Start(kStart);
  EXPECT_TRUE(pass.Open());
  pr::Counters end = kStart;
  end.uses[kTeleport] += 1;
  const auto r = pass.End(end);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r->uses[kTeleport], 1u);
  EXPECT_FALSE(pass.Open());
  EXPECT_FALSE(pass.End(end).has_value()) << "a second end of the same pass writes no second record";
}

TEST(PassRecords, ASecondStartBeginsThePassAgain) {
  pr::Pass pass;
  pass.Start(kStart);
  pr::Counters again = kStart;
  again.uses[kVeil] += kTwoUses;
  pass.Start(again);
  const auto r = pass.End(again);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r->uses[kVeil], 0u) << "counted from the second start";
}

}  // namespace
