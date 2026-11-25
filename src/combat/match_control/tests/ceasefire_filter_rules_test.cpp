// Tests of the PAUSE cease-fire filter's decision (src/combat/match_control/ceasefire_filter_rules.h). Each case is read against
// HookedDCE in src/runtime/combat/veilnet.cpp: it drops EVT_CEASE_FIRE_OFF, EVT_LOCAL_CEASE_FIRE_OFF and EVT_LOCAL_CEASE_FIRE_TOGGLE
// when `!g_own_cease` and the PAUSE byte is not PAUSE_OFF, and passes everything else to the real function.
#include "combat/match_control/ceasefire_filter_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace cf = nevr_combat::match_control::ceasefire_filter;
using nevr_combat::match_control::PauseState;

namespace {

// The events that must pass: the neighbours of each dropped symbol, the cease-fire-ON event, and the extremes.
constexpr std::uint64_t kCeaseFireOn = 0x16ec52a8762f90b1ULL;  // nevt_to_server_enable_combat_cease_fire (veilnet.cpp EVT_CEASE_FIRE_ON)
constexpr std::uint64_t kOtherEvent = 0xa4c9beeed373373eULL;   // delegate_OnDeath (drone_kill_targets.h)
constexpr std::uint64_t kAdjacent = 1;
constexpr unsigned kTopBit = 63;
constexpr std::uint8_t kOutsideState = 3;
constexpr std::uint8_t kLargestState = 0xFF;
constexpr std::uint8_t kFlip = 1;                   // the bit a mutated prologue byte flips
constexpr std::size_t kChangedIndex = 3;             // the byte the log-line case changes
constexpr std::uint8_t kChangedValue = 0x59;         // the byte was 0x58 (SUB RSP,0x58's immediate)
constexpr std::uint64_t kSummaryCount = 7;
constexpr std::uint64_t kExpectedRva = 0x510060;  // a PAUSE byte outside off, on and resuming: the old test is `!= PAUSE_OFF`

struct Dropped {
  std::uint64_t event;
  cf::Drop which;
};
constexpr Dropped kDropped[] = {
    {cf::kEventCeaseFireOff, cf::Drop::kCeaseFireOff},
    {cf::kEventLocalCeaseFireOff, cf::Drop::kLocalCeaseFireOff},
    {cf::kEventLocalCeaseFireToggle, cf::Drop::kLocalCeaseFireToggle},
};

const PauseState kShown[] = {PauseState::kOn, PauseState::kResuming, static_cast<PauseState>(kOutsideState),
                                         static_cast<PauseState>(kLargestState)};

constexpr std::uint64_t kPassed[] = {
    kCeaseFireOn,
    kOtherEvent,
    0,
    ~std::uint64_t{0},
    cf::kEventCeaseFireOff + kAdjacent,
    cf::kEventCeaseFireOff - kAdjacent,
    cf::kEventLocalCeaseFireOff ^ kAdjacent,
    cf::kEventLocalCeaseFireToggle ^ (kAdjacent << kTopBit),
};

}  // namespace

TEST(CeasefireFilterRules, TheThreeEventsAreDroppedWhileAnyPauseIsShown) {
  for (const Dropped& d : kDropped) {
    for (const PauseState state : kShown) {
      SCOPED_TRACE(cf::DropName(d.which));
      EXPECT_EQ(cf::Decide(d.event, state, false), d.which) << "pause=" << static_cast<unsigned>(state);
    }
  }
}

TEST(CeasefireFilterRules, TheThreeEventsPassWhilePauseIsOff) {
  for (const Dropped& d : kDropped) {
    SCOPED_TRACE(cf::DropName(d.which));
    EXPECT_EQ(cf::Decide(d.event, PauseState::kOff, false), cf::Drop::kNone);
  }
}

TEST(CeasefireFilterRules, TheOwnRaisePassesInEveryPauseState) {
  for (const Dropped& d : kDropped) {
    for (const PauseState state : kShown) {
      SCOPED_TRACE(cf::DropName(d.which));
      EXPECT_EQ(cf::Decide(d.event, state, true), cf::Drop::kNone) << "pause=" << static_cast<unsigned>(state);
    }
    EXPECT_EQ(cf::Decide(d.event, PauseState::kOff, true), cf::Drop::kNone);
  }
}

TEST(CeasefireFilterRules, EveryOtherEventPassesInEveryPauseState) {
  for (const std::uint64_t event : kPassed) {
    SCOPED_TRACE(cf::Hex64(event));
    EXPECT_EQ(cf::Decide(event, PauseState::kOff, false), cf::Drop::kNone);
    for (const PauseState state : kShown) {
      EXPECT_EQ(cf::Decide(event, state, false), cf::Drop::kNone) << "pause=" << static_cast<unsigned>(state);
      EXPECT_EQ(cf::Decide(event, state, true), cf::Drop::kNone) << "own raise, pause=" << static_cast<unsigned>(state);
    }
  }
}

TEST(CeasefireFilterRules, EachDropHasItsOwnName) {
  EXPECT_STREQ(cf::DropName(cf::Drop::kCeaseFireOff), "nevt_to_server_disable_combat_cease_fire");
  EXPECT_STREQ(cf::DropName(cf::Drop::kLocalCeaseFireOff), "evt_disable_combat_local_cease_fire");
  EXPECT_STREQ(cf::DropName(cf::Drop::kLocalCeaseFireToggle), "evt_toggle_combat_local_cease_fire");
  EXPECT_STREQ(cf::DropName(cf::Drop::kNone), "");
}

TEST(CeasefireFilterRules, TheOwnRaiseScopeIsActiveOnlyWhileAlive) {
  ASSERT_FALSE(cf::OwnRaiseActive());
  {
    const cf::OwnRaise outer;
    EXPECT_TRUE(cf::OwnRaiseActive());
    {
      const cf::OwnRaise inner;
      EXPECT_TRUE(cf::OwnRaiseActive());
    }
    EXPECT_TRUE(cf::OwnRaiseActive()) << "the outer scope is still alive";
  }
  EXPECT_FALSE(cf::OwnRaiseActive());
}

TEST(CeasefireFilterRules, TheOwnRaiseScopeFeedsTheDecision) {
  EXPECT_EQ(cf::Decide(cf::kEventCeaseFireOff, PauseState::kOn, cf::OwnRaiseActive()), cf::Drop::kCeaseFireOff);
  const cf::OwnRaise raise;
  EXPECT_EQ(cf::Decide(cf::kEventCeaseFireOff, PauseState::kOn, cf::OwnRaiseActive()), cf::Drop::kNone);
}

TEST(CeasefireFilterRules, TheTargetsAreTheirPins) {
  EXPECT_EQ(cf::kDispatchVa, cf::kImageBase + cf::kDispatchRva);
  EXPECT_EQ(cf::kDispatchRva, kExpectedRva);
  EXPECT_EQ(cf::kPrologueSize, cf::kPrologue.size());
}

TEST(CeasefireFilterRules, ThePrologueCheckNamesTheFirstDifferingByte) {
  cf::Prologue live = cf::kPrologue;
  const cf::PrologueVerdict match = cf::CheckPrologue(live);
  EXPECT_TRUE(match.matched);
  EXPECT_EQ(match.firstDifference, cf::kNoDifference);
  for (std::size_t i = 0; i < cf::kPrologueSize; ++i) {
    SCOPED_TRACE("byte " + std::to_string(i));
    live = cf::kPrologue;
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlip);
    const cf::PrologueVerdict verdict = cf::CheckPrologue(live);
    EXPECT_FALSE(verdict.matched);
    EXPECT_EQ(verdict.firstDifference, i);
    if (i + 1 < cf::kPrologueSize) {  // a later difference does not move the first one
      live[i + 1] = static_cast<std::uint8_t>(live[i + 1] ^ kFlip);
      EXPECT_EQ(cf::CheckPrologue(live).firstDifference, i);
    }
  }
}

TEST(CeasefireFilterRules, TheLogLinesCarryTheirFields) {
  cf::Prologue live = cf::kPrologue;
  live[kChangedIndex] = kChangedValue;
  EXPECT_EQ(cf::RefusedLine(0x140510060, live, cf::CheckPrologue(live)),
            "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=0x140510060 rva=0x510060 "
            "expected=4883ec58488b4158 actual=4883ec59488b4158 first_difference=3 reason=prologue_mismatch "
            "consequence=\"nothing stops a component event from lifting the cease fire during PAUSE\"");
  EXPECT_EQ(cf::RefusedLine(0x140510060, "overlap", nullptr),
            "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=0x140510060 rva=0x510060 "
            "reason=overlap consequence=\"nothing stops a component event from lifting the cease fire during PAUSE\"");
  EXPECT_EQ(cf::RefusedLine(0x140510060, "detour_failed", "MH_ERROR_NOT_EXECUTABLE"),
            "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=0x140510060 rva=0x510060 "
            "reason=detour_failed status=MH_ERROR_NOT_EXECUTABLE "
            "consequence=\"nothing stops a component event from lifting the cease fire during PAUSE\"");
  EXPECT_EQ(cf::AppliedLine(0x140510060),
            "[NEVR.COMBAT] hook applied module=ceasefire_filter name=DispatchComponentEvent va=0x140510060 rva=0x510060");
  EXPECT_EQ(cf::DropLine(cf::Drop::kLocalCeaseFireToggle, PauseState::kResuming),
            "[NEVR.COMBAT] component event dropped module=ceasefire_filter event=evt_toggle_combat_local_cease_fire pause=2 "
            "consequence=\"the pause's cease fire stays on\"");
  EXPECT_EQ(cf::SummaryLine(kSummaryCount),
            "[NEVR.COMBAT] component event drops summary module=ceasefire_filter dropped=7 "
            "consequence=\"each was a cease-fire-off event held back while PAUSE was shown\"");
}
