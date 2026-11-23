// S56b: the input filter list and the rule for when its filters run (runtime/patch/input_filter_rules.h). Pure: a fake
// input state and fake filters, with no game image and no log. Each filter records its own pointer in its own slot, so a
// case can tell which filter saw which state.

#include <gtest/gtest.h>

#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

#include "runtime/patch/input_filter_rules.h"

namespace {

using nevr_input::ApplyResult;
using nevr_input::InputFilter;
using nevr_input::InputFilterList;
using nevr_input::kInputStateBytes;
using nevr_input::kIndexTriggerRawOffset;
using nevr_input::kMaxInputFilters;
using nevr_input::kNoFilterId;
using nevr_input::kNoFilterIndex;
using nevr_input::OvrInputState;

constexpr std::size_t kFilterCount = kMaxInputFilters + 1;  // one more than the list holds, for the refusal case
constexpr float kMarkedTrigger = 0.5f;
constexpr int kSuccess = 0;
constexpr int kEmptySlotResult = static_cast<int>(0xfffffc14u);  // the wrapper's result when its slot is empty
constexpr int kMinimumResult = INT_MIN;
constexpr int kMaximumResult = INT_MAX;
constexpr int kOneFailure = -1;
constexpr int kPositiveResult = 1;
constexpr std::size_t kWrapperMemsetLength = 0x78;  // independent of kInputStateBytes: the wrapper's LEA R8D,[R9+0x78]
constexpr std::size_t kGameReadOffset = 0x54;       // independent of kIndexTriggerRawOffset: the game's per-hand read
constexpr unsigned kUnknownId = 999;
// The filters' own marks (Mark<n> pushes n), and the counts the cases expect.
constexpr int kMark1 = 1;
constexpr int kMark2 = 2;
constexpr int kMark3 = 3;
constexpr int kMark4 = 4;
constexpr int kThrowerMark = 100;
constexpr int kLogicThrowerMark = 101;
constexpr std::size_t kTwo = 2;
constexpr std::size_t kThree = 3;
constexpr std::size_t kFirstIndex = 0;
constexpr std::size_t kSecondIndex = 1;
constexpr std::size_t kThirdIndex = 2;

std::vector<int> g_order;
std::array<const OvrInputState*, kFilterCount + 1> g_seen{};  // g_seen[n] is the state filter n was given

// The filter for position `kId` in the test: it notes its own id and the state it was given, in its own slot.
template <int kId>
void Mark(OvrInputState& state) {
  g_order.push_back(kId);
  g_seen[kId] = &state;
}

// Filters 1 to kFilterCount, built from the count so that the test follows kMaxInputFilters.
template <std::size_t... I>
std::array<InputFilter, sizeof...(I)> MarkTable(std::index_sequence<I...>) {
  return {&Mark<static_cast<int>(I) + 1>...};
}

const std::array<InputFilter, kFilterCount> kMarks = MarkTable(std::make_index_sequence<kFilterCount>{});

// Filters that throw, each a different std::exception type, after noting their mark.
void Thrower(OvrInputState& state) {
  static_cast<void>(state);
  g_order.push_back(kThrowerMark);
  throw std::runtime_error("filter failed");
}
void LogicThrower(OvrInputState& state) {
  static_cast<void>(state);
  g_order.push_back(kLogicThrowerMark);
  throw std::logic_error("filter failed");
}

class InputFilterRules : public ::testing::Test {
 protected:
  void SetUp() override {
    g_order.clear();
    g_seen.fill(nullptr);
    std::memset(&state_, 0, sizeof state_);
  }

  InputFilterList list_;
  OvrInputState state_{};
};

}  // namespace

TEST_F(InputFilterRules, StateHasTheSizeAndTheReadOffsetOfTheGamesOvrInputState) {
  // The wrapper's memset length is 0x78, and the game's per-hand loop reads IndexTriggerRaw at +0x54 (FINDING-S56a).
  EXPECT_EQ(sizeof(OvrInputState), kInputStateBytes);
  EXPECT_EQ(sizeof(OvrInputState), kWrapperMemsetLength);
  EXPECT_EQ(offsetof(OvrInputState, indexTriggerRaw), kIndexTriggerRawOffset);
  EXPECT_EQ(kIndexTriggerRawOffset, kGameReadOffset);
}

TEST_F(InputFilterRules, AFilterWritesTheBytesAtItsFieldsOffset) {
  // The field is where the game reads it: the right trigger's raw value, at +0x54 + one float.
  state_.indexTriggerRaw[1] = kMarkedTrigger;
  float seen = 0.0f;
  std::memcpy(&seen, reinterpret_cast<const std::uint8_t*>(&state_) + kIndexTriggerRawOffset + sizeof(float), sizeof seen);
  EXPECT_EQ(seen, kMarkedTrigger);
}

TEST_F(InputFilterRules, ShouldFilterRunsOnlyOnANonNegativeResultWithAState) {
  // Every result the wrapper returns that matters, with and without a state. Only success with a state runs the filters.
  const std::array<int, 6> results = {kSuccess, kPositiveResult, kMaximumResult, kOneFailure, kMinimumResult, kEmptySlotResult};
  for (const int result : results) {
    SCOPED_TRACE(result);
    EXPECT_EQ(nevr_input::ShouldFilter(result, &state_), result >= 0);
    EXPECT_FALSE(nevr_input::ShouldFilter(result, nullptr));
  }
}

TEST_F(InputFilterRules, ASuccessResultIsFilteredAndTheEmptySlotResultIsNot) {
  // The case the rule exists for: 0xfffffc14 leaves the state zeroed, and a filter that ran on it would write into zeros.
  EXPECT_TRUE(nevr_input::ShouldFilter(kSuccess, &state_));
  EXPECT_FALSE(nevr_input::ShouldFilter(kEmptySlotResult, &state_));
}

TEST_F(InputFilterRules, RegisterRefusesANullFilterAndKeepsTheList) {
  EXPECT_EQ(list_.Register(nullptr), kNoFilterId);
  EXPECT_EQ(list_.Count(), 0u);
}

TEST_F(InputFilterRules, ApplyRunsTheFiltersInRegistrationOrderOnTheSameState) {
  const unsigned one = list_.Register(kMarks[0]);
  const unsigned two = list_.Register(kMarks[1]);
  const unsigned three = list_.Register(kMarks[2]);
  EXPECT_NE(one, kNoFilterId);
  EXPECT_NE(two, one);
  EXPECT_NE(three, two);
  EXPECT_NE(three, one);
  const ApplyResult applied = list_.Apply(state_);
  EXPECT_EQ(applied.ran, kThree);
  EXPECT_EQ(applied.threw, 0u);
  EXPECT_EQ(applied.firstThrowIndex, kNoFilterIndex);
  EXPECT_EQ(g_order, (std::vector<int>{kMark1, kMark2, kMark3}));
  // Each filter was handed this call's state, and each recorded it in its own slot.
  EXPECT_EQ(g_seen[kMark1], &state_);
  EXPECT_EQ(g_seen[kMark2], &state_);
  EXPECT_EQ(g_seen[kMark3], &state_);
}

TEST_F(InputFilterRules, AFullListRefusesTheNextFilterAndRunsOnlyTheRest) {
  // kMaxInputFilters registrations succeed; the next is refused, and the refusal changes neither the count nor the run.
  for (std::size_t i = 0; i < kMaxInputFilters; ++i) {
    SCOPED_TRACE(i);
    EXPECT_NE(list_.Register(kMarks[i]), kNoFilterId);
  }
  EXPECT_EQ(list_.Count(), kMaxInputFilters);
  // ASSERT: a list that took a ninth filter has written past its array, and the rest of this case would read past it too.
  ASSERT_EQ(list_.Register(kMarks[kMaxInputFilters]), kNoFilterId);
  EXPECT_EQ(list_.Count(), kMaxInputFilters);
  EXPECT_EQ(list_.Apply(state_).ran, kMaxInputFilters);
  std::vector<int> expected;
  for (std::size_t i = 0; i < kMaxInputFilters; ++i) expected.push_back(static_cast<int>(i) + 1);
  EXPECT_EQ(g_order, expected);
  EXPECT_EQ(g_seen[kMaxInputFilters + 1], nullptr);  // the refused filter never ran
}

TEST_F(InputFilterRules, UnregisterRemovesOnlyThatFilterAndKeepsTheOrderOfTheRest) {
  const unsigned one = list_.Register(kMarks[0]);
  const unsigned two = list_.Register(kMarks[1]);
  const unsigned three = list_.Register(kMarks[2]);
  EXPECT_TRUE(list_.Unregister(two));
  EXPECT_EQ(list_.Count(), kTwo);
  EXPECT_EQ(list_.Apply(state_).ran, kTwo);
  EXPECT_EQ(g_order, (std::vector<int>{kMark1, kMark3}));
  EXPECT_NE(one, three);
}

TEST_F(InputFilterRules, UnregisterOfTheFirstShiftsEveryLaterFilterDownByOne) {
  // Three filters, the first removed: each later one moves down one place, so a register after it fills the end and
  // nothing runs twice.
  const unsigned one = list_.Register(kMarks[0]);
  list_.Register(kMarks[1]);
  list_.Register(kMarks[2]);
  EXPECT_TRUE(list_.Unregister(one));
  EXPECT_EQ(list_.Count(), kTwo);
  list_.Register(kMarks[3]);
  EXPECT_EQ(list_.Apply(state_).ran, kThree);
  EXPECT_EQ(g_order, (std::vector<int>{kMark2, kMark3, kMark4}));
}

TEST_F(InputFilterRules, UnregisterOfAnUnknownOrNoIdFailsAndChangesNothing) {
  list_.Register(kMarks[0]);
  EXPECT_FALSE(list_.Unregister(kNoFilterId));
  EXPECT_FALSE(list_.Unregister(kUnknownId));
  EXPECT_EQ(list_.Count(), 1u);
  EXPECT_EQ(list_.Apply(state_).ran, 1u);
  EXPECT_EQ(g_order, (std::vector<int>{kMark1}));
}

TEST_F(InputFilterRules, AFilterRegisteredAfterAnUnregisterRunsLast) {
  const unsigned one = list_.Register(kMarks[0]);
  const unsigned two = list_.Register(kMarks[1]);
  EXPECT_TRUE(list_.Unregister(one));
  const unsigned four = list_.Register(kMarks[3]);
  // An id is never given twice, not even after the filter that had it is gone.
  EXPECT_NE(four, one);
  EXPECT_NE(four, two);
  EXPECT_EQ(list_.Apply(state_).ran, kTwo);
  EXPECT_EQ(g_order, (std::vector<int>{kMark2, kMark4}));
}

TEST_F(InputFilterRules, AThrowingFilterIsCaughtAndTheFiltersAfterItStillRun) {
  // A std::exception from a filter never leaves Apply; the filter after it runs on the same state.
  list_.Register(kMarks[0]);
  list_.Register(&Thrower);
  list_.Register(kMarks[2]);
  ApplyResult applied;
  EXPECT_NO_THROW(applied = list_.Apply(state_));
  EXPECT_EQ(applied.ran, kThree);
  EXPECT_EQ(applied.threw, 1u);
  EXPECT_EQ(applied.firstThrowIndex, kSecondIndex);
  EXPECT_EQ(g_order, (std::vector<int>{kMark1, kThrowerMark, kMark3}));
  EXPECT_EQ(g_seen[kMark3], &state_);
}

TEST_F(InputFilterRules, TwoThrowingFiltersAreBothCountedAndTheFirstIsNamed) {
  // Two different std::exception types, at index 0 and index 2: both caught, both counted, the first one's index kept.
  list_.Register(&Thrower);
  list_.Register(kMarks[1]);
  list_.Register(&LogicThrower);
  ApplyResult applied;
  EXPECT_NO_THROW(applied = list_.Apply(state_));
  EXPECT_EQ(applied.ran, kThree);
  EXPECT_EQ(applied.threw, kTwo);
  EXPECT_EQ(applied.firstThrowIndex, kFirstIndex);
  EXPECT_NE(applied.firstThrowIndex, kThirdIndex);
  EXPECT_EQ(g_order, (std::vector<int>{kThrowerMark, kMark2, kLogicThrowerMark}));
}

TEST_F(InputFilterRules, AnEmptyListRunsNothingAndSaysSo) {
  const ApplyResult applied = list_.Apply(state_);
  EXPECT_EQ(applied.ran, 0u);
  EXPECT_EQ(applied.threw, 0u);
  EXPECT_EQ(applied.firstThrowIndex, kNoFilterIndex);
  EXPECT_TRUE(g_order.empty());
  for (const auto* seen : g_seen) EXPECT_EQ(seen, nullptr);
}
