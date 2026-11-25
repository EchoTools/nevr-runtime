// Tests for combat/match_control/match_control_state.h: the server's match-control state (docs/adr/0050-combat-message-schema.md
// sections 3 to 5). Each ask is taken in a private match and refused in a public one, a change announces the rules or the map, an
// unchanged value announces nothing, a new session resets the rules once, and every announcement is read back through the S14 decoder
// (match_control_announce_rules.h), so a body the state sends is one the receiver accepts. The defaults are tied to the runtime's
// mailbox (src/runtime/combat/rules_state.h), which this test may include and the state may not.
//
// The literals are the ADR's bounds and the runtime's defaults, each written once in a named constant. A case names the veilnet.cpp
// line it re-expresses.
#include "combat/match_control/match_control_state.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "combat/match_control/match_control_announce_rules.h"
#include "combat/match_control/match_control_asks_rules.h"
#include "runtime/combat/rules_state.h"

namespace mc = nevr_combat::match_control;

namespace {

// The rules defaults the runtime writes at a new session (rules_state.h: LOADOUTS all, POINT RATE x1, PAUSE off).
constexpr std::uint32_t kStartRate = nevr_combat::rules::kRateDefault;
constexpr std::uint8_t kStartLoadoutValue = nevr_combat::rules::kLoadoutAll;
constexpr std::uint8_t kStartPauseValue = static_cast<std::uint8_t>(nevr_combat::rules::Pause::kOff);

// The rate one step past the top of kRateSteps, and the ask one step past the bottom (ADR 0050 section 5: 1 to 10 quarters).
constexpr std::uint8_t kRateAboveTop = mc::kMaxRateQuarters + 1;
constexpr std::uint8_t kRateBelowBottom = mc::kMinRateQuarters - 1;

// The map count (ADR 0050 section 5: 0 to 3), and the index one past the last map.
constexpr std::uint8_t kMapAboveLast = mc::kMaxMap + 1;
// The map the reset-after-switch case asks for (index 2 of 0 to 3).
constexpr std::uint8_t kMapIndexTwo = 2;

// The distinct session generations the reset cases observe (0 is "no session yet" and is its own case).
constexpr std::uint64_t kFirstGeneration = 1;
constexpr std::uint64_t kSecondGeneration = 2;

// The game types of server/game_type_table.h and the names the runtime's privacy rule is tested with.
constexpr std::string_view kPrivateEchoArena = "echo_arena_private";
constexpr std::string_view kPrivateEchoCombat = "echo_combat_private";
constexpr std::string_view kPrivateSocial = "social_2.0_private";
constexpr std::string_view kPublicEchoArena = "echo_arena";
constexpr std::string_view kPublicEcho = "echo_combat";
constexpr std::string_view kUpperCasePrivate = "ECHO_PRIVATE";
constexpr std::string_view kEmptyGameType = "";

mc::AskContext PrivateCtx() {
  mc::AskContext ctx;
  ctx.privacy = mc::PrivacyState::kPrivate;
  return ctx;
}

mc::AskContext PublicCtx() {
  mc::AskContext ctx;
  ctx.privacy = mc::PrivacyState::kPublic;
  return ctx;
}

mc::RulesAsk LoadoutAsk(mc::Loadout l) {
  mc::RulesAsk ask;
  ask.rule = mc::AskRule::kLoadout;
  ask.loadout = l;
  return ask;
}

mc::RulesAsk Series10Ask(bool on) {
  mc::RulesAsk ask;
  ask.rule = mc::AskRule::kSeries10Only;
  ask.on = on;
  return ask;
}

mc::RulesAsk RateAsk(std::uint8_t quarters) {
  mc::RulesAsk ask;
  ask.rule = mc::AskRule::kRate;
  ask.quarters = quarters;
  return ask;
}

mc::RulesAsk PauseAsk(bool on) {
  mc::RulesAsk ask;
  ask.rule = mc::AskRule::kPause;
  ask.on = on;
  return ask;
}

mc::MapAsk MapAskOf(std::uint8_t map) {
  mc::MapAsk ask;
  ask.map = map;
  return ask;
}

// The announcement of an outcome, which must be a rules body.
mc::RulesMessage RulesOf(const mc::AskOutcome& out) {
  EXPECT_TRUE(out.rules.has_value()) << "an accepted change must announce";
  return out.rules.value_or(mc::RulesMessage{});
}

// Every body the state sends must be one the S14 decoder accepts and reads back to the same nine fields. The round trip is the check
// that the announce is not a value the receiver refuses (ADR 0050 section 3: a sender never sends what its decoder refuses).
void ExpectRulesRoundTrip(const mc::RulesMessage& sent) {
  const std::string body = mc::EncodeRules(sent);
  ASSERT_FALSE(body.empty()) << "EncodeRules refused a state the state produced";
  const mc::Decoded<mc::RulesMessage> got = mc::DecodeRules(body);
  ASSERT_TRUE(got.Ok()) << "DecodeRules refused its own output: " << mc::RefusalName(got.refusal);
  EXPECT_EQ(got.value.loadout, sent.loadout);
  EXPECT_EQ(got.value.series10Only, sent.series10Only);
  EXPECT_EQ(got.value.pause, sent.pause);
  EXPECT_EQ(got.value.payloadMap, sent.payloadMap);
  EXPECT_EQ(got.value.drivingToCheckpoint, sent.drivingToCheckpoint);
  EXPECT_EQ(got.value.pauseQueued, sent.pauseQueued);
  EXPECT_EQ(got.value.pointRate, sent.pointRate);
  EXPECT_EQ(got.value.payloadSpeed, sent.payloadSpeed);
  EXPECT_EQ(got.value.roundTotalS, sent.roundTotalS);
}

}  // namespace

// ---- The privacy rule (veilnet.cpp SessionPrivacy; runtime match_type.h PrivacyOf)

TEST(MatchControlStatePrivacy, NoSessionIsUnknown) {
  EXPECT_EQ(mc::ClassifyGameType(std::nullopt), mc::PrivacyState::kUnknown);
}

TEST(MatchControlStatePrivacy, PrivateNamesArePrivate) {
  EXPECT_EQ(mc::ClassifyGameType(kPrivateEchoArena), mc::PrivacyState::kPrivate);
  EXPECT_EQ(mc::ClassifyGameType(kPrivateEchoCombat), mc::PrivacyState::kPrivate);
  EXPECT_EQ(mc::ClassifyGameType(kPrivateSocial), mc::PrivacyState::kPrivate);
}

TEST(MatchControlStatePrivacy, OtherNamesArePublicIncludingEmpty) {
  EXPECT_EQ(mc::ClassifyGameType(kPublicEchoArena), mc::PrivacyState::kPublic);
  EXPECT_EQ(mc::ClassifyGameType(kPublicEcho), mc::PrivacyState::kPublic);
  EXPECT_EQ(mc::ClassifyGameType(kEmptyGameType), mc::PrivacyState::kPublic);
}

TEST(MatchControlStatePrivacy, MatchIsCaseSensitiveAsTheRuntimeRuleIs) {
  EXPECT_EQ(mc::ClassifyGameType(kUpperCasePrivate), mc::PrivacyState::kPublic);
}

// ---- The gates: match control off, then a private match (veilnet.cpp Handle)

TEST(MatchControlStateGate, MatchControlOffRefusesEveryAskEvenInAPrivateMatch) {
  mc::MatchControlState s(/*matchControlOn=*/false);
  const mc::AskOutcome rules = s.Ask(PauseAsk(true), PrivateCtx());
  EXPECT_EQ(rules.refusal, mc::StateRefusal::kMatchControlOff);
  EXPECT_FALSE(rules.changed);
  const mc::AskOutcome map = s.Ask(MapAskOf(0), PrivateCtx());
  EXPECT_EQ(map.refusal, mc::StateRefusal::kMatchControlOff);
  EXPECT_FALSE(s.MapSwitchUnderWay());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
}

TEST(MatchControlStateGate, MatchControlOffTakesPrecedenceOverPublicMatch) {
  mc::MatchControlState s(/*matchControlOn=*/false);
  EXPECT_EQ(s.Ask(LoadoutAsk(mc::Loadout::kNew), PublicCtx()).refusal, mc::StateRefusal::kMatchControlOff);
}

TEST(MatchControlStateGate, PublicMatchRefusesEachRuleAskAndChangesNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  for (const mc::RulesAsk& ask : {LoadoutAsk(mc::Loadout::kNew), Series10Ask(true), RateAsk(kStartRate + 1), PauseAsk(true)}) {
    const mc::AskOutcome out = s.Ask(ask, PublicCtx());
    EXPECT_EQ(out.refusal, mc::StateRefusal::kNotPrivate);
    EXPECT_FALSE(out.changed);
    EXPECT_FALSE(out.rules.has_value());
  }
  EXPECT_EQ(s.GetLoadout(), mc::Loadout::kAll);
  EXPECT_FALSE(s.Series10Only());
  EXPECT_EQ(s.PointRate(), kStartRate);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
}

TEST(MatchControlStateGate, UnknownMatchIsRefusedAsNotPrivate) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx;  // privacy kUnknown: no session yet
  EXPECT_EQ(s.Ask(Series10Ask(true), ctx).refusal, mc::StateRefusal::kNotPrivate);
  EXPECT_EQ(s.Ask(MapAskOf(0), ctx).refusal, mc::StateRefusal::kNotPrivate);
  EXPECT_FALSE(s.Series10Only());
}

TEST(MatchControlStateGate, PublicMatchRefusesMapAskAndLeavesNoSwitchUnderWay) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(MapAskOf(0), PublicCtx());
  EXPECT_EQ(out.refusal, mc::StateRefusal::kNotPrivate);
  EXPECT_FALSE(out.mapSwitch.has_value());
  EXPECT_FALSE(s.MapSwitchUnderWay());
}

TEST(MatchControlStateGate, PrivateMatchAcceptsEachRuleAndMapKind) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_EQ(s.Ask(LoadoutAsk(mc::Loadout::kClassic), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.Ask(Series10Ask(true), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.Ask(RateAsk(kStartRate + 1), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.Ask(PauseAsk(true), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.Ask(MapAskOf(0), PrivateCtx()).refusal, mc::StateRefusal::kNone);
}

// ---- LOADOUTS (veilnet.cpp `p.id <= LOADOUT_NEW`, announce only on a change)

TEST(MatchControlStateLoadout, EachValueChangesOnceAndAnnouncesOnce) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  for (const mc::Loadout l : {mc::Loadout::kClassic, mc::Loadout::kNew, mc::Loadout::kAll}) {
    SCOPED_TRACE(static_cast<int>(l));
    const mc::AskOutcome out = s.Ask(LoadoutAsk(l), PrivateCtx());
    EXPECT_TRUE(out.changed);
    EXPECT_EQ(RulesOf(out).loadout, l);
    EXPECT_EQ(s.GetLoadout(), l);
    // The same value again is accepted and changes nothing: no announcement.
    const mc::AskOutcome again = s.Ask(LoadoutAsk(l), PrivateCtx());
    EXPECT_EQ(again.refusal, mc::StateRefusal::kNone);
    EXPECT_FALSE(again.changed);
    EXPECT_FALSE(again.rules.has_value());
  }
}

// ---- SERIES-10 ONLY (veilnet.cpp `rule_ask && (p.id & WANT_CHASSIS)`)

TEST(MatchControlStateSeries10, EachFlagChangesOnlyWhenItMoves) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_FALSE(s.Ask(Series10Ask(false), PrivateCtx()).changed);  // off to off: nothing
  const mc::AskOutcome on = s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_TRUE(on.changed);
  EXPECT_TRUE(RulesOf(on).series10Only);
  EXPECT_FALSE(s.Ask(Series10Ask(true), PrivateCtx()).changed);  // on to on: nothing
  const mc::AskOutcome off = s.Ask(Series10Ask(false), PrivateCtx());
  EXPECT_TRUE(off.changed);
  EXPECT_FALSE(RulesOf(off).series10Only);
}

// ---- POINT RATE and PAYLOAD SPEED (veilnet.cpp `g_payload_map ? g_pspeed : g_rate`, kRateSteps)

TEST(MatchControlStateRate, EveryStepSetsPointRateAndAnnouncesItExactly) {
  for (std::uint8_t q = mc::kMinRateQuarters; q <= mc::kMaxRateQuarters; ++q) {
    SCOPED_TRACE(static_cast<int>(q));
    mc::MatchControlState s(/*matchControlOn=*/true);
    const mc::AskOutcome out = s.Ask(RateAsk(q), PrivateCtx());
    if (q == kStartRate) {
      EXPECT_FALSE(out.changed);  // the default step: accepted, nothing moves
      EXPECT_FALSE(out.rules.has_value());
    } else {
      EXPECT_TRUE(out.changed);
      EXPECT_EQ(RulesOf(out).pointRate, q);
    }
    EXPECT_EQ(s.PointRate(), q);
    EXPECT_EQ(s.PayloadSpeed(), kStartRate);  // the other row is untouched
  }
}

TEST(MatchControlStateRate, OnAPayloadMapTheSameAskSetsPayloadSpeedOnly) {
  for (std::uint8_t q = mc::kMinRateQuarters; q <= mc::kMaxRateQuarters; ++q) {
    SCOPED_TRACE(static_cast<int>(q));
    mc::MatchControlState s(/*matchControlOn=*/true);
    mc::AskContext ctx = PrivateCtx();
    ctx.payloadMap = true;
    const mc::AskOutcome out = s.Ask(RateAsk(q), ctx);
    EXPECT_EQ(s.PayloadSpeed(), q);
    EXPECT_EQ(s.PointRate(), kStartRate);
    if (q != kStartRate) {
      EXPECT_TRUE(out.changed);
      EXPECT_EQ(RulesOf(out).payloadSpeed, q);
      EXPECT_EQ(RulesOf(out).pointRate, kStartRate);
    }
  }
}

TEST(MatchControlStateRate, BelowTheBottomStepIsOutOfRangeAndChangesNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(RateAsk(kRateBelowBottom), PrivateCtx());
  EXPECT_EQ(out.refusal, mc::StateRefusal::kOutOfRange);
  EXPECT_FALSE(out.changed);
  EXPECT_EQ(s.PointRate(), kStartRate);
}

TEST(MatchControlStateRate, AboveTheTopStepIsOutOfRangeAndChangesNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(RateAsk(kRateAboveTop), PrivateCtx());
  EXPECT_EQ(out.refusal, mc::StateRefusal::kOutOfRange);
  EXPECT_FALSE(out.changed);
  EXPECT_EQ(s.PointRate(), kStartRate);
}

TEST(MatchControlStateRate, BothBoundsItself) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_EQ(s.Ask(RateAsk(mc::kMinRateQuarters), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.PointRate(), mc::kMinRateQuarters);
  EXPECT_EQ(s.Ask(RateAsk(mc::kMaxRateQuarters), PrivateCtx()).refusal, mc::StateRefusal::kNone);
  EXPECT_EQ(s.PointRate(), mc::kMaxRateQuarters);
}

// ---- PAUSE (veilnet.cpp `want`, the queue of a payload map's pause)

TEST(MatchControlStatePause, OffToOnAnnouncesOn) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(PauseAsk(true), PrivateCtx());
  EXPECT_TRUE(out.changed);
  EXPECT_EQ(RulesOf(out).pause, mc::PauseState::kOn);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
}

TEST(MatchControlStatePause, OnToOffGoesIntoTheResumeCountdown) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  const mc::AskOutcome out = s.Ask(PauseAsk(false), PrivateCtx());
  EXPECT_TRUE(out.changed);
  EXPECT_EQ(RulesOf(out).pause, mc::PauseState::kResuming);
  EXPECT_EQ(s.Pause(), mc::PauseState::kResuming);
}

TEST(MatchControlStatePause, ResumingToOnGoesStraightToOn) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  s.Ask(PauseAsk(false), PrivateCtx());
  const mc::AskOutcome out = s.Ask(PauseAsk(true), PrivateCtx());
  EXPECT_TRUE(out.changed);
  EXPECT_EQ(RulesOf(out).pause, mc::PauseState::kOn);
}

TEST(MatchControlStatePause, OffWithUnpauseIsNoChange) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(PauseAsk(false), PrivateCtx());
  EXPECT_FALSE(out.changed);
  EXPECT_FALSE(out.rules.has_value());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
}

TEST(MatchControlStatePause, OnWithPauseIsNoChange) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  const mc::AskOutcome out = s.Ask(PauseAsk(true), PrivateCtx());
  EXPECT_FALSE(out.changed);
  EXPECT_FALSE(out.rules.has_value());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
}

TEST(MatchControlStatePause, ResumingWithUnpauseIsNoChange) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  s.Ask(PauseAsk(false), PrivateCtx());
  const mc::AskOutcome out = s.Ask(PauseAsk(false), PrivateCtx());
  EXPECT_FALSE(out.changed);
  EXPECT_EQ(s.Pause(), mc::PauseState::kResuming);
}

TEST(MatchControlStatePause, PayloadMapPauseWaitsForACheckpointAndQueuesOnce) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.pauseWaitsForCheckpoint = true;
  const mc::AskOutcome first = s.Ask(PauseAsk(true), ctx);
  EXPECT_TRUE(first.changed);
  EXPECT_TRUE(RulesOf(first).pauseQueued);
  EXPECT_EQ(RulesOf(first).pause, mc::PauseState::kOff);  // the pause does not start
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  EXPECT_TRUE(s.PauseQueued());
  // The queue is set already: a second pause changes nothing and announces nothing.
  const mc::AskOutcome second = s.Ask(PauseAsk(true), ctx);
  EXPECT_FALSE(second.changed);
  EXPECT_FALSE(second.rules.has_value());
}

TEST(MatchControlStatePause, PayloadMapWithoutTheWaitPausesAtOnce) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.pauseWaitsForCheckpoint = false;
  s.Ask(PauseAsk(true), ctx);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
  EXPECT_FALSE(s.PauseQueued());
}

TEST(MatchControlStatePause, ResumingWithAPayloadWaitStillGoesOnAtOnce) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  s.Ask(PauseAsk(false), PrivateCtx());  // resuming
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.pauseWaitsForCheckpoint = true;
  s.Ask(PauseAsk(true), ctx);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
  EXPECT_FALSE(s.PauseQueued());
}

// ---- PAUSE's resume countdown (veilnet.cpp RESUME_MS and ApplyPause) and the queued payload pause (veilnet.cpp ApplyPayload)

// RESUME_MS of veilnet.cpp (line 577), and the tick the countdown starts at.
constexpr std::uint64_t kStockResumeMs = 5000;
constexpr std::uint64_t kResumeStartMs = 1000;

mc::AskContext PayloadMapCtx(bool waitsForCheckpoint) {
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.pauseWaitsForCheckpoint = waitsForCheckpoint;
  return ctx;
}

TEST(MatchControlStatePauseClock, TheCountdownIsTheStockFiveSeconds) {
  EXPECT_EQ(mc::kResumeMs, kStockResumeMs);
  EXPECT_EQ(mc::ResumeEndsAt(kResumeStartMs), kResumeStartMs + kStockResumeMs);
}

TEST(MatchControlStatePauseClock, TheCountdownIsDueOnlyAtItsEnd) {
  const std::uint64_t ends = mc::ResumeEndsAt(kResumeStartMs);
  EXPECT_FALSE(mc::ResumeDue(ends - 1, ends));
  EXPECT_TRUE(mc::ResumeDue(ends, ends));
  EXPECT_TRUE(mc::ResumeDue(ends + 1, ends));
}

TEST(MatchControlStatePauseClock, TheCountdownEndsResumingInOffAndAnnouncesIt) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PrivateCtx());
  s.Ask(PauseAsk(false), PrivateCtx());
  ASSERT_EQ(s.Pause(), mc::PauseState::kResuming);
  const std::optional<mc::RulesMessage> due = s.ResumeEnded(PrivateCtx());
  ASSERT_TRUE(due.has_value());
  EXPECT_EQ(due->pause, mc::PauseState::kOff);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  EXPECT_FALSE(s.ResumeEnded(PrivateCtx()).has_value());  // the countdown ends once
}

TEST(MatchControlStatePauseClock, NoCountdownEndsFromRunningOrPaused) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_FALSE(s.ResumeEnded(PrivateCtx()).has_value());  // running
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  s.Ask(PauseAsk(true), PrivateCtx());
  EXPECT_FALSE(s.ResumeEnded(PrivateCtx()).has_value());  // paused: no countdown is running
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
}

TEST(MatchControlStatePayloadTick, AQueuedPauseStartsAtTheFirstCheckpointAndAnnouncesIt) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskContext ctx = PayloadMapCtx(/*waitsForCheckpoint=*/true);
  s.Ask(PauseAsk(true), ctx);
  ASSERT_TRUE(s.PauseQueued());
  EXPECT_FALSE(s.PayloadTick(ctx, /*checkpointReached=*/false).has_value());  // no checkpoint: still queued
  EXPECT_TRUE(s.PauseQueued());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  const std::optional<mc::RulesMessage> moved = s.PayloadTick(ctx, /*checkpointReached=*/true);
  ASSERT_TRUE(moved.has_value());
  EXPECT_EQ(moved->pause, mc::PauseState::kOn);
  EXPECT_FALSE(moved->pauseQueued);
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
  EXPECT_FALSE(s.PauseQueued());
}

TEST(MatchControlStatePayloadTick, AQueueIsDroppedWhenTheMatchIsNoLongerAPayloadMap) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PayloadMapCtx(/*waitsForCheckpoint=*/true));
  ASSERT_TRUE(s.PauseQueued());
  const std::optional<mc::RulesMessage> dropped = s.PayloadTick(PrivateCtx(), /*checkpointReached=*/true);
  ASSERT_TRUE(dropped.has_value());
  EXPECT_FALSE(dropped->pauseQueued);
  EXPECT_EQ(dropped->pause, mc::PauseState::kOff);
  EXPECT_FALSE(s.PauseQueued());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);  // a checkpoint starts nothing once the queue is gone
}

TEST(MatchControlStatePayloadTick, AQueueNoLongerNeededIsDroppedAndTheOnPauseStays) {
  // A pause asked without the wait (the payload is held) turns the pause on while an earlier queue is still set (Cat's queue
  // is not cleared by an ask). The tick drops the queue and leaves the pause on.
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PayloadMapCtx(/*waitsForCheckpoint=*/true));
  ASSERT_TRUE(s.PauseQueued());
  s.Ask(PauseAsk(true), PayloadMapCtx(/*waitsForCheckpoint=*/false));
  ASSERT_EQ(s.Pause(), mc::PauseState::kOn);
  ASSERT_TRUE(s.PauseQueued());
  const std::optional<mc::RulesMessage> moved = s.PayloadTick(PayloadMapCtx(/*waitsForCheckpoint=*/false), /*checkpointReached=*/false);
  ASSERT_TRUE(moved.has_value());
  EXPECT_FALSE(s.PauseQueued());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOn);
}

TEST(MatchControlStatePayloadTick, WithNoQueueNothingMoves) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_FALSE(s.PayloadTick(PayloadMapCtx(/*waitsForCheckpoint=*/true), /*checkpointReached=*/true).has_value());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  EXPECT_FALSE(s.PauseQueued());
}

TEST(MatchControlStatePayloadTick, AResetDropsTheQueueSoACheckpointStartsNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(PauseAsk(true), PayloadMapCtx(/*waitsForCheckpoint=*/true));
  s.Reset();
  EXPECT_FALSE(s.PayloadTick(PayloadMapCtx(/*waitsForCheckpoint=*/true), /*checkpointReached=*/true).has_value());
  EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
}

// ---- The round total in the announcement (ADR 0050 section 5: finite, 0 to kRoundSecondsMax, a 32-bit float)

TEST(MatchControlStateRoundTotal, BoundsAreAcceptedAndAnnounced) {
  for (const float t : {0.0f, mc::kRoundSecondsMax}) {
    SCOPED_TRACE(static_cast<double>(t));
    mc::MatchControlState s(/*matchControlOn=*/true);
    mc::AskContext ctx = PrivateCtx();
    ctx.roundTotalS = t;
    const mc::AskOutcome out = s.Ask(PauseAsk(true), ctx);
    EXPECT_EQ(out.refusal, mc::StateRefusal::kNone);
    EXPECT_EQ(RulesOf(out).roundTotalS, t);
  }
}

TEST(MatchControlStateRoundTotal, JustPastEitherBoundIsOutOfRangeAndChangesNothing) {
  const float above = std::nextafter(mc::kRoundSecondsMax, std::numeric_limits<float>::infinity());
  const float below = -1.0f;
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  for (const float t : {above, below, nan, inf}) {
    SCOPED_TRACE(static_cast<double>(t));
    mc::MatchControlState s(/*matchControlOn=*/true);
    mc::AskContext ctx = PrivateCtx();
    ctx.roundTotalS = t;
    const mc::AskOutcome out = s.Ask(PauseAsk(true), ctx);
    EXPECT_EQ(out.refusal, mc::StateRefusal::kOutOfRange);
    EXPECT_FALSE(out.changed);
    EXPECT_EQ(s.Pause(), mc::PauseState::kOff);
  }
}

// ---- MAP SWITCH (veilnet.cpp `g_map_want`, the announce on acceptance, the map 0 to 3 bound)

TEST(MatchControlStateMap, EachIndexInRangeIsAcceptedAndAnnouncedAsItsSwitch) {
  for (std::uint8_t m = 0; m <= mc::kMaxMap; ++m) {
    SCOPED_TRACE(static_cast<int>(m));
    mc::MatchControlState s(/*matchControlOn=*/true);
    const mc::AskOutcome out = s.Ask(MapAskOf(m), PrivateCtx());
    EXPECT_TRUE(out.changed);
    EXPECT_FALSE(out.ignored);
    ASSERT_TRUE(out.mapSwitch.has_value());
    EXPECT_EQ(out.mapSwitch->map, m);
    EXPECT_FALSE(out.rules.has_value());  // a map ask announces the switch, not the rules
    EXPECT_TRUE(s.MapSwitchUnderWay());
  }
}

TEST(MatchControlStateMap, AskWhileASwitchIsUnderWayHasNoEffectAndNoAnnouncement) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(MapAskOf(0), PrivateCtx());
  const mc::AskOutcome out = s.Ask(MapAskOf(1), PrivateCtx());
  EXPECT_EQ(out.refusal, mc::StateRefusal::kNone);
  EXPECT_TRUE(out.ignored);
  EXPECT_FALSE(out.changed);
  EXPECT_FALSE(out.mapSwitch.has_value());
}

TEST(MatchControlStateMap, AfterTheSwitchIsDoneAMapAskIsTakenAgain) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(MapAskOf(0), PrivateCtx());
  s.MapSwitchDone();
  EXPECT_FALSE(s.MapSwitchUnderWay());
  const mc::AskOutcome out = s.Ask(MapAskOf(kMapIndexTwo), PrivateCtx());
  ASSERT_TRUE(out.mapSwitch.has_value());
  EXPECT_EQ(out.mapSwitch->map, kMapIndexTwo);
}

TEST(MatchControlStateMap, IndexOneAboveTheLastMapIsOutOfRange) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  const mc::AskOutcome out = s.Ask(MapAskOf(kMapAboveLast), PrivateCtx());
  EXPECT_EQ(out.refusal, mc::StateRefusal::kOutOfRange);
  EXPECT_FALSE(out.mapSwitch.has_value());
  EXPECT_FALSE(s.MapSwitchUnderWay());
}

TEST(MatchControlStateMap, MapAskLeavesTheRulesAsTheyWere) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(RateAsk(kStartRate + 1), PrivateCtx());
  s.Ask(MapAskOf(mc::kMaxMap), PrivateCtx());
  EXPECT_EQ(s.PointRate(), kStartRate + 1);
  EXPECT_EQ(s.GetLoadout(), mc::Loadout::kAll);
}

// ---- The session reset (veilnet.cpp NoticeNewSession, ResetRules; rules_state.h NewSessionSeen)

TEST(MatchControlStateSession, GenerationZeroChangesNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_FALSE(s.ObserveSession(0));
  EXPECT_TRUE(s.Series10Only());
}

TEST(MatchControlStateSession, TheFirstSessionTheProcessSeesIsNotANewOne) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_FALSE(s.ObserveSession(kFirstGeneration));
  EXPECT_TRUE(s.Series10Only());
}

TEST(MatchControlStateSession, AnotherGenerationResetsOnceAndTheSameOneAgainDoesNot) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_FALSE(s.ObserveSession(kFirstGeneration));
  s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_TRUE(s.ObserveSession(kSecondGeneration));
  EXPECT_FALSE(s.Series10Only());
  s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_FALSE(s.ObserveSession(kSecondGeneration));  // the same session: no second reset
  EXPECT_TRUE(s.Series10Only());
}

TEST(MatchControlStateSession, ResetRestoresEveryDefaultTheRuntimeWritesAtANewSession) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(LoadoutAsk(mc::Loadout::kNew), PrivateCtx());
  s.Ask(Series10Ask(true), PrivateCtx());
  s.Ask(RateAsk(kRateAboveTop - 1), PrivateCtx());
  mc::AskContext payload = PrivateCtx();
  payload.payloadMap = true;
  s.Ask(RateAsk(mc::kMaxRateQuarters - 1), payload);
  s.Ask(PauseAsk(true), PrivateCtx());
  s.Reset();
  EXPECT_EQ(static_cast<std::uint8_t>(s.GetLoadout()), kStartLoadoutValue);
  EXPECT_FALSE(s.Series10Only());
  EXPECT_EQ(s.PointRate(), kStartRate);
  EXPECT_EQ(s.PayloadSpeed(), kStartRate);
  EXPECT_EQ(static_cast<std::uint8_t>(s.Pause()), kStartPauseValue);
  EXPECT_FALSE(s.PauseQueued());
}

TEST(MatchControlStateSession, ResetClearsAQueuedPause) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.pauseWaitsForCheckpoint = true;
  s.Ask(PauseAsk(true), ctx);
  ASSERT_TRUE(s.PauseQueued());
  s.Reset();
  EXPECT_FALSE(s.PauseQueued());
}

TEST(MatchControlStateSession, ResetDoesNotEndAMapSwitchUnderWay) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(MapAskOf(1), PrivateCtx());
  s.Reset();
  EXPECT_TRUE(s.MapSwitchUnderWay());
}

// ---- Every announcement the state sends is one the S14 decoder accepts and reads back

TEST(MatchControlStateAnnounce, EveryRulesAnnouncementRoundTripsThroughTheDecoder) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx = PrivateCtx();
  ctx.roundTotalS = 0.0f;
  ExpectRulesRoundTrip(RulesOf(s.Ask(LoadoutAsk(mc::Loadout::kClassic), ctx)));
  ExpectRulesRoundTrip(RulesOf(s.Ask(Series10Ask(true), ctx)));
  ExpectRulesRoundTrip(RulesOf(s.Ask(RateAsk(kRateAboveTop - 1), ctx)));
  ExpectRulesRoundTrip(RulesOf(s.Ask(PauseAsk(true), ctx)));
  ExpectRulesRoundTrip(RulesOf(s.Ask(PauseAsk(false), ctx)));
  mc::AskContext payload = ctx;
  payload.payloadMap = true;
  payload.pauseWaitsForCheckpoint = true;
  payload.drivingToCheckpoint = true;
  ExpectRulesRoundTrip(RulesOf(s.Ask(RateAsk(mc::kMinRateQuarters + 1), payload)));
}

TEST(MatchControlStateAnnounce, EveryMapAnnouncementRoundTripsThroughTheDecoder) {
  for (std::uint8_t m = 0; m <= mc::kMaxMap; ++m) {
    SCOPED_TRACE(static_cast<int>(m));
    mc::MatchControlState s(/*matchControlOn=*/true);
    const mc::AskOutcome out = s.Ask(MapAskOf(m), PrivateCtx());
    ASSERT_TRUE(out.mapSwitch.has_value());
    const std::string body = mc::EncodeMapSwitch(*out.mapSwitch);
    ASSERT_FALSE(body.empty());
    const mc::Decoded<mc::MapSwitchMessage> got = mc::DecodeMapSwitch(body);
    ASSERT_TRUE(got.Ok());
    EXPECT_EQ(got.value.map, m);
  }
}

TEST(MatchControlStateAnnounce, SnapshotCarriesTheRulesTheStateHolds) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(LoadoutAsk(mc::Loadout::kNew), PrivateCtx());
  s.Ask(Series10Ask(true), PrivateCtx());
  mc::AskContext ctx = PrivateCtx();
  ctx.roundTotalS = 1.0f;
  const mc::RulesMessage m = s.Snapshot(ctx);
  EXPECT_EQ(m.loadout, mc::Loadout::kNew);
  EXPECT_TRUE(m.series10Only);
  EXPECT_EQ(m.pause, mc::PauseState::kOff);
  EXPECT_EQ(m.pointRate, kStartRate);
  EXPECT_EQ(m.roundTotalS, 1.0f);
}

TEST(MatchControlStateSession, ZeroGenerationAfterASessionChangesNothing) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  EXPECT_FALSE(s.ObserveSession(kFirstGeneration));
  s.Ask(Series10Ask(true), PrivateCtx());
  EXPECT_FALSE(s.ObserveSession(0));
  EXPECT_TRUE(s.Series10Only());
}

TEST(MatchControlStateAnnounce, SnapshotCarriesThePayloadFlagsTheCallerHolds) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  mc::AskContext ctx = PrivateCtx();
  ctx.payloadMap = true;
  ctx.drivingToCheckpoint = true;
  const mc::RulesMessage m = s.Snapshot(ctx);
  EXPECT_TRUE(m.payloadMap);
  EXPECT_TRUE(m.drivingToCheckpoint);
}

TEST(MatchControlStateAnnounce, SnapshotCarriesPointRateAndPayloadSpeedInTheirOwnFields) {
  mc::MatchControlState s(/*matchControlOn=*/true);
  s.Ask(RateAsk(mc::kMaxRateQuarters), PrivateCtx());  // POINT RATE to the top step
  const mc::RulesMessage m = s.Snapshot(PrivateCtx());
  EXPECT_EQ(m.pointRate, static_cast<std::uint32_t>(mc::kMaxRateQuarters));
  EXPECT_EQ(m.payloadSpeed, kStartRate);
}

TEST(MatchControlStateGate, EveryRefusalTokenHasItsADRName) {
  EXPECT_STREQ(mc::StateRefusalName(mc::StateRefusal::kNone), "none");
  EXPECT_STREQ(mc::StateRefusalName(mc::StateRefusal::kMatchControlOff), "match_control_off");
  EXPECT_STREQ(mc::StateRefusalName(mc::StateRefusal::kNotPrivate), "not_private");
  EXPECT_STREQ(mc::StateRefusalName(mc::StateRefusal::kOutOfRange), "out_of_range");
}
