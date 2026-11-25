// Tests of PAUSE's game-thread decisions (src/combat/match_control/pause_effects_rules.h). Each case names the line of VeilNet's ApplyPause
// (src/runtime/combat/veilnet.cpp at release/v6.20.0 492e4620e) it was written from. What an event means is EchoCombat's claim and is not
// tested here: the cases test when the event is raised.
#include "combat/match_control/pause_effects_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "nevr/symbol_hash.h"

namespace mc = nevr_combat::match_control;
namespace pe = nevr_combat::match_control::pause_effects;
using mc::PauseState;
using mc::Role;

namespace {

constexpr std::uint64_t kT0 = 100000;  // a start time that is not 0, so a "0 means none" mistake shows
constexpr std::uint64_t kOneMs = 1;
constexpr std::uint64_t kTwoMs = 2;
constexpr std::uint64_t kThreeMs = 3;
constexpr std::uint64_t kFiveMs = 5;
constexpr std::uint64_t kTwoPokeDelays = 2 * pe::kPossessionPokeDelayMs;
constexpr std::uint64_t kTwoCountdownSteps = 2 * pe::kCountdownStepMs;
constexpr std::uint64_t kIdleSteps = 10;  // seconds the countdown test lets pass before it begins
constexpr int kTrailingSteps = 2;         // seconds the countdown test watches after the last number
constexpr int kJumpedSteps = 2;           // seconds a frame jumps over in one go
constexpr std::size_t kTwoSteps = 2;
constexpr std::size_t kThreeSteps = 3;
constexpr std::size_t kSevenSteps = 7;
constexpr std::size_t kFourLabels = 4;
constexpr std::size_t kSecondTry = 1;  // the index in kRespawnAfterMs of the second raise
constexpr std::size_t kLastTry = 2;    // ... and of the third
constexpr std::size_t kThirdStep = 2;
constexpr std::uint64_t kCount = 7;  // a capture tick's running count

constexpr std::uint8_t kQuarters = 4;  // a rate in quarters (x1)
constexpr pe::PageCells kCells = {1, 1, kQuarters, 0, kQuarters};
constexpr std::size_t kCellCount = 5;

constexpr std::uint64_t kCanvasA = 0x1111;
constexpr std::uint64_t kCanvasB = 0x1112;
constexpr std::uint64_t kElementA = 0x2222;
constexpr std::uint64_t kElementB = 0x2223;
constexpr std::uint32_t kHandleA = 0x33;
constexpr std::uint32_t kHandleB = 0x34;
constexpr std::uint64_t kCanvasFirstFiller = 0x9000;
constexpr std::uint64_t kCanvasOverflow = 0xA000;

pe::FrameInput Client(PauseState paused, std::uint64_t now) {
  pe::FrameInput in;
  in.role = Role::kClient;
  in.paused = paused;
  in.sessionReady = true;
  in.pageCells = kCells;
  in.nowMs = now;
  return in;
}

pe::FrameInput Server(PauseState paused, std::uint64_t now) {
  pe::FrameInput in = Client(paused, now);
  in.role = Role::kServer;
  return in;
}

// A state whose page was already drawn, so a case sees only the effect it tests.
pe::State Primed() {
  pe::State state;
  state.pageDrawn = kCells;
  return state;
}

std::size_t Count(const pe::Plan& plan, pe::StepKind kind) {
  std::size_t n = 0;
  for (std::size_t i = 0; i < plan.count; ++i) n += plan.steps[i].kind == kind ? 1 : 0;
  return n;
}

}  // namespace

// ---- the events' names (veilnet.cpp:1137 to 1139, :589, :590, :1210, :1443)

struct NamedEvent {
  const char* name;
  std::uint64_t hash;
};

std::vector<NamedEvent> AllEvents() {
  std::vector<NamedEvent> all = {
      {"nevt_to_server_enable_combat_cease_fire", pe::kEventCeaseFireOn},
      {"nevt_to_server_disable_combat_cease_fire", pe::kEventCeaseFireOff},
      {"nevt_force_respawn", pe::kEventForceRespawn},
      {"nevt_all_update_state", pe::kEventAllUpdateState},
      {"delegate_onlobbymemberalignmentchanged", pe::kEventAlignmentChanged},
      {"delegate_OnPossessionChanged", pe::kEventPossessionChanged},
  };
  static const std::array<const char*, pe::kCountdownFrom> countdown = {
      "evt_vo_anc_countdown_01", "evt_vo_anc_countdown_02", "evt_vo_anc_countdown_03", "evt_vo_anc_countdown_04", "evt_vo_anc_countdown_05"};
  for (std::size_t n = 1; n <= static_cast<std::size_t>(pe::kCountdownFrom); ++n) all.push_back({countdown[n - 1], pe::kCountdownEvents[n]});
  return all;
}

TEST(PauseEffectsRules, EachEventIsTheHashOfItsName) {
  for (const NamedEvent& event : AllEvents()) {
    SCOPED_TRACE(event.name);
    EXPECT_EQ(EchoVR::CSymbol64Hash(event.name), event.hash);
  }
}

TEST(PauseEffectsRules, EachEventHasItsWordForTheRecords) {
  const std::vector<std::pair<std::uint64_t, std::string_view>> words = {
      {pe::kEventCeaseFireOn, "cease_fire_on"},
      {pe::kEventCeaseFireOff, "cease_fire_off"},
      {pe::kEventForceRespawn, "force_respawn"},
      {pe::kEventAllUpdateState, "all_update_state"},
      {pe::kEventAlignmentChanged, "alignment_changed"},
      {pe::kEventPossessionChanged, "possession_changed"},
  };
  for (const auto& [event, word] : words) EXPECT_EQ(pe::EventWord(event), word);
  for (std::size_t n = 1; n <= static_cast<std::size_t>(pe::kCountdownFrom); ++n) EXPECT_EQ(pe::EventWord(pe::kCountdownEvents[n]), "countdown") << n;
  EXPECT_EQ(pe::EventWord(0), "unknown");
}

TEST(PauseEffectsRules, TheEventsAreDistinct) {
  const std::vector<NamedEvent> all = AllEvents();
  for (std::size_t i = 0; i < all.size(); ++i) {
    for (std::size_t j = i + 1; j < all.size(); ++j) EXPECT_NE(all[i].hash, all[j].hash) << all[i].name << " and " << all[j].name;
  }
}


// ---- the server (veilnet.cpp:1577 to 1583)

TEST(PauseEffectsRules, ServerPausingRaisesCeaseFireOnThenResetsAndAnnouncesTheCapturePoints) {  // :1578 to :1583
  pe::State state = Primed();
  const pe::Plan plan = pe::Decide(Server(PauseState::kOn, kT0), state);
  ASSERT_EQ(plan.count, kTwoSteps);
  EXPECT_EQ(plan.steps[0].kind, pe::StepKind::kRaiseEvent);
  EXPECT_EQ(plan.steps[0].event, pe::kEventCeaseFireOn);
  EXPECT_TRUE(plan.steps[0].ownCeaseFire);  // :1579, g_own_cease
  EXPECT_EQ(plan.steps[0].reason, pe::kReasonCeaseFireOn);
  EXPECT_EQ(plan.steps[1].kind, pe::StepKind::kCapturePoints);
  EXPECT_TRUE(plan.steps[1].reset);
  EXPECT_TRUE(plan.steps[1].announce);  // ResetCapturePoints() is ForEachCapturePoint(true, true)
  ASSERT_TRUE(plan.transition.has_value());
  EXPECT_EQ(plan.transition->from, PauseState::kOff);
  EXPECT_EQ(plan.transition->to, PauseState::kOn);
  EXPECT_EQ(state.applied, PauseState::kOn);
}

TEST(PauseEffectsRules, ServerResumingResetsTheCapturePointsAgainAndRaisesNoCeaseFire) {  // :1578 (both non-off) and :1583
  pe::State state = Primed();
  state.applied = PauseState::kOn;
  const pe::Plan plan = pe::Decide(Server(PauseState::kResuming, kT0), state);
  ASSERT_EQ(plan.count, 1u);
  EXPECT_EQ(plan.steps[0].kind, pe::StepKind::kCapturePoints);
  EXPECT_TRUE(plan.steps[0].reset);
  EXPECT_TRUE(plan.steps[0].announce);
  EXPECT_EQ(Count(plan, pe::StepKind::kRaiseEvent), 0u);
}

TEST(PauseEffectsRules, ServerResumeEndingRaisesCeaseFireOffAndTouchesNoCapturePoint) {  // :1578, :1583 (paused is off)
  pe::State state = Primed();
  state.applied = PauseState::kResuming;
  const pe::Plan plan = pe::Decide(Server(PauseState::kOff, kT0), state);
  ASSERT_EQ(plan.count, 1u);
  EXPECT_EQ(plan.steps[0].event, pe::kEventCeaseFireOff);
  EXPECT_TRUE(plan.steps[0].ownCeaseFire);
  EXPECT_EQ(plan.steps[0].reason, pe::kReasonCeaseFireOff);
}

TEST(PauseEffectsRules, ServerPausingAgainFromResumingRaisesNoCeaseFireEvent) {  // :1578: resuming to on keeps the cease fire
  pe::State state = Primed();
  state.applied = PauseState::kResuming;
  const pe::Plan plan = pe::Decide(Server(PauseState::kOn, kT0), state);
  EXPECT_EQ(Count(plan, pe::StepKind::kRaiseEvent), 0u);
  EXPECT_EQ(Count(plan, pe::StepKind::kCapturePoints), 1u);
}

TEST(PauseEffectsRules, ServerEffectsRunOncePerTransition) {  // :1573 (paused != g_pause_applied)
  pe::State state = Primed();
  EXPECT_EQ(pe::Decide(Server(PauseState::kOn, kT0), state).count, kTwoSteps);
  const pe::Plan again = pe::Decide(Server(PauseState::kOn, kT0 + kOneMs), state);
  EXPECT_EQ(again.count, 0u);
  EXPECT_FALSE(again.transition.has_value());
}

TEST(PauseEffectsRules, ServerWaitsForTheSessionAndThenDoesTheTransition) {  // :1573 (g_real_dispatch && g_netgame)
  pe::State state = Primed();
  pe::FrameInput in = Server(PauseState::kOn, kT0);
  in.sessionReady = false;
  const pe::Plan waiting = pe::Decide(in, state);
  EXPECT_EQ(waiting.count, 0u);
  EXPECT_EQ(state.applied, PauseState::kOff);  // not taken yet: the next frame does it
  in.sessionReady = true;
  EXPECT_EQ(pe::Decide(in, state).count, kTwoSteps);
  EXPECT_EQ(state.applied, PauseState::kOn);
}

TEST(PauseEffectsRules, ServerDoesNoClientEffect) {  // every client block is `!g_server`
  pe::State state = Primed();
  pe::FrameInput in = Server(PauseState::kOn, kT0);
  in.matchLive = true;
  in.labelsWritable = true;
  in.pauseQueued = true;
  in.pauseAllowed = true;  // a client with this byte set would label the button
  (void)pe::Decide(in, state);
  in.nowMs = kT0 + pe::kPauseAllowedDelayMs + pe::kPossessionPokeDelayMs + pe::kRespawnAfterMs[kLastTry];
  const pe::Plan later = pe::Decide(in, state);
  EXPECT_EQ(later.count, 0u);
  EXPECT_FALSE(state.possessionPokeAtMs.has_value());
  EXPECT_FALSE(state.liveSinceMs.has_value());
  EXPECT_EQ(state.labelShown, pe::kLabelTeamReady);
}

// ---- the client's war-room respawn (veilnet.cpp:1584 to 1587, :1600 to 1609)

TEST(PauseEffectsRules, ClientPausingSendsThePlayerToTheWarRoomOnce) {  // :1584
  pe::State state = Primed();
  const pe::Plan plan = pe::Decide(Client(PauseState::kOn, kT0), state);
  ASSERT_EQ(plan.count, 1u);
  EXPECT_EQ(plan.steps[0].event, pe::kEventForceRespawn);
  EXPECT_FALSE(plan.steps[0].ownCeaseFire);
  EXPECT_EQ(plan.steps[0].reason, pe::kReasonForceRespawn);
  EXPECT_EQ(plan.steps[0].number, 1);
  EXPECT_EQ(state.respawnSent, 1);
  EXPECT_EQ(state.respawnStartedMs, kT0);
}

TEST(PauseEffectsRules, ClientTriesTheWarRoomThreeTimesAtTheListedTimes) {  // :1445 to :1448, :1600 to :1608
  pe::State state = Primed();
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kOn, kT0), state), pe::StepKind::kRaiseEvent), 1u);
  std::array<std::uint64_t, pe::kRespawnTries> raisedAt = {kT0, 0, 0};
  std::size_t raised = 1;
  for (std::uint64_t t = kT0 + kOneMs; t < kT0 + pe::kRespawnAfterMs[kLastTry] + pe::kCountdownStepMs; ++t) {
    const pe::Plan plan = pe::Decide(Client(PauseState::kOn, t), state);
    for (std::size_t i = 0; i < plan.count; ++i) {
      if (plan.steps[i].kind != pe::StepKind::kRaiseEvent) continue;
      EXPECT_EQ(plan.steps[i].event, pe::kEventForceRespawn);
      EXPECT_EQ(plan.steps[i].reason, pe::kReasonForceRespawnAgain);
      ASSERT_LT(raised, raisedAt.size());
      EXPECT_EQ(plan.steps[i].number, static_cast<int>(raised) + 1);
      raisedAt[raised++] = t;
    }
  }
  ASSERT_EQ(raised, static_cast<std::size_t>(pe::kRespawnTries));
  EXPECT_EQ(raisedAt[1], kT0 + pe::kRespawnAfterMs[kSecondTry]);
  EXPECT_EQ(raisedAt[2], kT0 + pe::kRespawnAfterMs[kLastTry]);
  EXPECT_EQ(state.respawnSent, pe::kRespawnTries);
}

TEST(PauseEffectsRules, ClientRespawnAgainWaitsForTheSession) {  // :1600 (g_real_dispatch && g_netgame)
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kOn, kT0), state);
  pe::FrameInput in = Client(PauseState::kOn, kT0 + pe::kRespawnAfterMs[kSecondTry]);
  in.sessionReady = false;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRaiseEvent), 0u);
  EXPECT_EQ(state.respawnSent, 1);
  in.sessionReady = true;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRaiseEvent), 1u);
}

TEST(PauseEffectsRules, ClientRespawnAgainOnlyWhileThePauseIsOn) {  // :1600 (paused == PAUSE_ON)
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kOn, kT0), state);
  const pe::Plan plan = pe::Decide(Client(PauseState::kResuming, kT0 + pe::kRespawnAfterMs[kSecondTry]), state);
  for (std::size_t i = 0; i < plan.count; ++i) EXPECT_NE(plan.steps[i].reason, pe::kReasonForceRespawnAgain);  // the countdown's raise is another
  EXPECT_EQ(state.respawnSent, 1);
}

TEST(PauseEffectsRules, ClientPausingAgainStartsTheTriesAgain) {  // :1586 and :1587 on each transition to on
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kOn, kT0), state);
  (void)pe::Decide(Client(PauseState::kResuming, kT0 + kOneMs), state);
  const pe::Plan plan = pe::Decide(Client(PauseState::kOn, kT0 + kTwoMs), state);
  EXPECT_EQ(Count(plan, pe::StepKind::kRaiseEvent), 1u);
  EXPECT_EQ(state.respawnSent, 1);
  EXPECT_EQ(state.respawnStartedMs, kT0 + kTwoMs);
}

// ---- the client's countdown voice (veilnet.cpp:1588 to 1591, :1614 to 1625)

TEST(PauseEffectsRules, ClientCountdownSaysFiveAtOnceThenOneEachSecond) {  // :1616 to :1620
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOn, kT0);
  (void)pe::Decide(in, state);
  const std::uint64_t start = kT0 + kIdleSteps * pe::kCountdownStepMs;
  std::array<int, pe::kCountdownFrom> said = {};
  std::size_t n = 0;
  for (std::uint64_t t = start; t <= start + (pe::kCountdownFrom + kTrailingSteps) * pe::kCountdownStepMs; t += kOneMs) {
    const pe::Plan plan = pe::Decide(Client(PauseState::kResuming, t), state);
    for (std::size_t i = 0; i < plan.count; ++i) {
      if (plan.steps[i].reason != pe::kReasonCountdown) continue;
      ASSERT_LT(n, said.size());
      EXPECT_EQ(plan.steps[i].kind, pe::StepKind::kRaiseEvent);
      EXPECT_EQ(plan.steps[i].event, pe::kCountdownEvents[static_cast<std::size_t>(plan.steps[i].number)]);
      said[n++] = plan.steps[i].number;
      EXPECT_EQ(t, start + static_cast<std::uint64_t>(pe::kCountdownFrom - plan.steps[i].number) * pe::kCountdownStepMs);
    }
  }
  ASSERT_EQ(n, said.size());
  for (std::size_t i = 0; i < said.size(); ++i) EXPECT_EQ(said[i], pe::kCountdownFrom - static_cast<int>(i));
}

TEST(PauseEffectsRules, ClientCountdownSkipsTheNumbersAFrameJumpedOver) {  // :1617 (left < g_countdown_said, said in one raise)
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kResuming, kT0), state);  // the transition: no event
  const pe::Plan late = pe::Decide(Client(PauseState::kResuming, kT0 + kTwoCountdownSteps + 1), state);
  ASSERT_EQ(Count(late, pe::StepKind::kRaiseEvent), 1u);
  for (std::size_t i = 0; i < late.count; ++i) {
    if (late.steps[i].kind == pe::StepKind::kRaiseEvent) {
      EXPECT_EQ(late.steps[i].number, pe::kCountdownFrom - kJumpedSteps);
    }
  }
}

TEST(PauseEffectsRules, ClientCountdownSaysNothingPastTheEndOrWithoutTheSession) {  // :1616 (left >= 1), :1614
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kResuming, kT0), state);
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kResuming, kT0 + kOneMs * pe::kCountdownFrom * pe::kCountdownStepMs), state),
                  pe::StepKind::kRaiseEvent),
            0u);
  pe::State fresh = Primed();
  pe::FrameInput in = Client(PauseState::kResuming, kT0);
  (void)pe::Decide(in, fresh);
  in.sessionReady = false;
  EXPECT_EQ(Count(pe::Decide(in, fresh), pe::StepKind::kRaiseEvent), 0u);
}

TEST(PauseEffectsRules, ClientCountdownRestartsOnEachResumingTransition) {  // :1589 and :1590
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kResuming, kT0), state);  // the transition, and the first number in the same frame
  EXPECT_EQ(state.countdownStartMs, kT0);
  EXPECT_EQ(state.countdownSaid, pe::kCountdownFrom);
  (void)pe::Decide(Client(PauseState::kResuming, kT0 + pe::kCountdownStepMs), state);  // says four
  EXPECT_EQ(state.countdownSaid, pe::kCountdownFrom - 1);
  (void)pe::Decide(Client(PauseState::kOn, kT0 + pe::kCountdownStepMs + kOneMs), state);
  const pe::Plan again = pe::Decide(Client(PauseState::kResuming, kT0 + pe::kCountdownStepMs + kTwoMs), state);
  EXPECT_EQ(state.countdownStartMs, kT0 + pe::kCountdownStepMs + kTwoMs);
  EXPECT_EQ(state.countdownSaid, pe::kCountdownFrom);  // five again: the count began again
  bool saidFive = false;
  for (std::size_t i = 0; i < again.count; ++i) saidFive = saidFive || (again.steps[i].reason == pe::kReasonCountdown && again.steps[i].number == pe::kCountdownFrom);
  EXPECT_TRUE(saidFive);
}

// ---- the capture points (veilnet.cpp:1593, :1610 to 1613)

TEST(PauseEffectsRules, ClientAnnouncesTheCapturePointsOnceAfterThePokeDelay) {  // :1593, :1610 to :1613
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kOn, kT0), state);
  ASSERT_TRUE(state.possessionPokeAtMs.has_value());
  EXPECT_EQ(*state.possessionPokeAtMs, kT0 + pe::kPossessionPokeDelayMs);
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kOn, kT0 + pe::kPossessionPokeDelayMs - kOneMs), state), pe::StepKind::kCapturePoints), 0u);
  const pe::Plan due = pe::Decide(Client(PauseState::kOn, kT0 + pe::kPossessionPokeDelayMs), state);
  ASSERT_EQ(Count(due, pe::StepKind::kCapturePoints), 1u);
  for (std::size_t i = 0; i < due.count; ++i) {
    if (due.steps[i].kind != pe::StepKind::kCapturePoints) continue;
    EXPECT_FALSE(due.steps[i].reset);  // the client never resets: the server's reset is what it announces
    EXPECT_TRUE(due.steps[i].announce);
    EXPECT_EQ(due.steps[i].reason, pe::kReasonPossessionAnnounce);
  }
  EXPECT_FALSE(state.possessionPokeAtMs.has_value());
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kOn, kT0 + kTwoPokeDelays), state), pe::StepKind::kCapturePoints), 0u);
}

TEST(PauseEffectsRules, ClientAnnouncesWhenTheCountdownBeginsAndNotWhenThePauseEnds) {  // :1593 (paused != PAUSE_OFF)
  pe::State resuming = Primed();
  (void)pe::Decide(Client(PauseState::kResuming, kT0), resuming);
  EXPECT_TRUE(resuming.possessionPokeAtMs.has_value());
  pe::State off = Primed();
  off.applied = PauseState::kResuming;
  (void)pe::Decide(Client(PauseState::kOff, kT0), off);
  EXPECT_FALSE(off.possessionPokeAtMs.has_value());
}

TEST(PauseEffectsRules, ClientAnnounceDoesNotWaitForTheSession) {  // :1610 (no g_netgame test; ForEachCapturePoint checks its own)
  pe::State state = Primed();
  (void)pe::Decide(Client(PauseState::kOn, kT0), state);
  pe::FrameInput in = Client(PauseState::kOn, kT0 + pe::kPossessionPokeDelayMs);
  in.sessionReady = false;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kCapturePoints), 1u);
}

// ---- the PAUSE-allowed byte (veilnet.cpp:587 to 588, :1626 to 1641)

TEST(PauseEffectsRules, PauseBecomesAllowedOneSecondAfterTheMatchWentLiveAndRaisesTheTwoEventsAfterTheWrite) {  // :1629 to :1636
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.matchLive = true;
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
  ASSERT_TRUE(state.liveSinceMs.has_value());
  EXPECT_EQ(*state.liveSinceMs, kT0);
  in.nowMs = kT0 + pe::kPauseAllowedDelayMs - kOneMs;
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
  in.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  const pe::Plan plan = pe::Decide(in, state);
  ASSERT_EQ(plan.count, kThreeSteps);
  EXPECT_EQ(plan.steps[0].kind, pe::StepKind::kWritePauseAllowed);
  EXPECT_TRUE(plan.steps[0].value);
  EXPECT_EQ(plan.steps[1].event, pe::kEventAllUpdateState);
  EXPECT_EQ(plan.steps[kThirdStep].event, pe::kEventAlignmentChanged);
  EXPECT_FALSE(plan.steps[1].ownCeaseFire);
  in.pauseAllowed = true;  // the byte as the write left it: nothing more
  in.nowMs += pe::kPauseAllowedDelayMs;
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
}

TEST(PauseEffectsRules, PauseStopsBeingAllowedWhenTheMatchIsNotLive) {  // :1629 (liveSince cleared), :1631, :1632
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.matchLive = true;
  in.pauseAllowed = true;
  state.liveSinceMs = kT0 - pe::kPauseAllowedDelayMs;  // live for the whole delay already
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
  in.matchLive = false;
  const pe::Plan plan = pe::Decide(in, state);
  ASSERT_EQ(plan.count, kThreeSteps);
  EXPECT_EQ(plan.steps[0].kind, pe::StepKind::kWritePauseAllowed);
  EXPECT_FALSE(plan.steps[0].value);
  EXPECT_FALSE(state.liveSinceMs.has_value());
}

TEST(PauseEffectsRules, PauseAllowedWaitsForTheSessionAndDoesNotStartItsClockWithout) {  // :1626 (g_real_dispatch && g_netgame)
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.matchLive = true;
  in.sessionReady = false;
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
  EXPECT_FALSE(state.liveSinceMs.has_value());
}

TEST(PauseEffectsRules, PauseAllowedIsTheClientsAlone) {  // :1626 (!g_server)
  pe::State state = Primed();
  pe::FrameInput in = Server(PauseState::kOff, kT0);
  in.matchLive = true;
  (void)pe::Decide(in, state);
  in.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  EXPECT_EQ(pe::Decide(in, state).count, 0u);
}

// ---- the label (veilnet.cpp:1644 to 1655)

TEST(PauseEffectsRules, LabelForCoversEveryInput) {  // :1644, :1645
  struct Row {
    bool allowed;
    PauseState paused;
    bool queued;
    std::string_view want;
  };
  const std::array<Row, 12> rows = {{
      {false, PauseState::kOff, false, pe::kLabelTeamReady},
      {false, PauseState::kOff, true, pe::kLabelTeamReady},
      {false, PauseState::kOn, false, pe::kLabelTeamReady},
      {false, PauseState::kOn, true, pe::kLabelTeamReady},
      {false, PauseState::kResuming, false, pe::kLabelTeamReady},
      {false, PauseState::kResuming, true, pe::kLabelTeamReady},
      {true, PauseState::kOff, false, pe::kLabelPause},
      {true, PauseState::kOff, true, pe::kLabelQueued},
      {true, PauseState::kOn, false, pe::kLabelUnpause},
      {true, PauseState::kOn, true, pe::kLabelUnpause},
      {true, PauseState::kResuming, false, pe::kLabelPause},
      {true, PauseState::kResuming, true, pe::kLabelQueued},
  }};
  for (const Row& row : rows) {
    SCOPED_TRACE(testing::Message() << "allowed=" << row.allowed << " paused=" << static_cast<int>(row.paused) << " queued=" << row.queued);
    EXPECT_EQ(pe::LabelFor(row.allowed, row.paused, row.queued), row.want);
  }
}

TEST(PauseEffectsRules, TheLabelIsSetOnceWhenItChangesAndOnlyWhenTheGameCanSetIt) {  // :1643, :1646, :1647
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.pauseAllowed = true;
  in.matchLive = true;
  state.liveSinceMs = kT0 - pe::kPauseAllowedDelayMs;
  in.labelsWritable = false;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kSetLabel), 0u);
  EXPECT_EQ(state.labelShown, pe::kLabelTeamReady);  // not taken: SetText was not there
  in.labelsWritable = true;
  const pe::Plan plan = pe::Decide(in, state);
  ASSERT_EQ(plan.count, 1u);
  EXPECT_EQ(plan.steps[0].kind, pe::StepKind::kSetLabel);
  EXPECT_EQ(plan.steps[0].text, pe::kLabelPause);
  EXPECT_EQ(plan.steps[0].reason, pe::kReasonLabel);
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kSetLabel), 0u);  // the same label is not written again
}

TEST(PauseEffectsRules, TheLabelFollowsThePauseByteThisFrameWrote) {  // :1644 reads g_rules[PAUSE_OK] after :1633 wrote it
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.matchLive = true;
  in.labelsWritable = true;
  (void)pe::Decide(in, state);
  in.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  const pe::Plan plan = pe::Decide(in, state);  // the byte reads 0 in `in`, and 1 after the write
  ASSERT_EQ(Count(plan, pe::StepKind::kSetLabel), 1u);
  EXPECT_EQ(plan.steps.at(plan.count - 1).text, pe::kLabelPause);
}

TEST(PauseEffectsRules, TheLabelIsUnpauseWhilePausedAndQueuedWhenAPauseIsQueued) {  // :1644, :1645
  pe::State state = Primed();
  pe::FrameInput in = Client(PauseState::kOn, kT0);
  in.pauseAllowed = true;
  in.matchLive = true;
  state.liveSinceMs = kT0 - pe::kPauseAllowedDelayMs;
  in.labelsWritable = true;
  const pe::Plan paused = pe::Decide(in, state);
  bool sawUnpause = false;
  for (std::size_t i = 0; i < paused.count; ++i) sawUnpause = sawUnpause || (paused.steps[i].kind == pe::StepKind::kSetLabel && paused.steps[i].text == pe::kLabelUnpause);
  EXPECT_TRUE(sawUnpause);
  in.paused = PauseState::kOff;
  in.pauseQueued = true;
  in.nowMs += kOneMs;
  const pe::Plan queued = pe::Decide(in, state);
  bool sawQueued = false;
  for (std::size_t i = 0; i < queued.count; ++i) sawQueued = sawQueued || (queued.steps[i].kind == pe::StepKind::kSetLabel && queued.steps[i].text == pe::kLabelQueued);
  EXPECT_TRUE(sawQueued);
}

TEST(PauseEffectsRules, ThePodiumsTeamReadyIsReplacedByTheLabelShownExceptOurOwnWrites) {  // :1166 to :1174
  EXPECT_TRUE(pe::IsReadyLabelWrite("TEAM READY", false));
  EXPECT_FALSE(pe::IsReadyLabelWrite("TEAM READY", true));
  EXPECT_FALSE(pe::IsReadyLabelWrite("PAUSE", false));
  EXPECT_EQ(pe::TextToDraw("TEAM READY", pe::kLabelPause, false), pe::kLabelPause);
  EXPECT_EQ(pe::TextToDraw("TEAM READY", pe::kLabelPause, true), "TEAM READY");
  EXPECT_EQ(pe::TextToDraw("TEAM READY", pe::kLabelTeamReady, false), "TEAM READY");
  EXPECT_EQ(pe::TextToDraw("SOMETHING ELSE", pe::kLabelPause, false), "SOMETHING ELSE");
}

TEST(PauseEffectsRules, TheLabelBookKeepsEachLabelOnceAndAtMostEight) {  // :1144, :1168 to :1171
  pe::LabelBook book;
  const pe::LabelKey key = {kCanvasA, kElementA, kHandleA};
  EXPECT_EQ(book.Note(key), pe::LabelNote::kAdded);
  EXPECT_EQ(book.Note(key), pe::LabelNote::kKnown);
  EXPECT_EQ(book.Note({kCanvasB, kElementA, kHandleA}), pe::LabelNote::kAdded);  // each field alone makes a different label
  EXPECT_EQ(book.Note({kCanvasA, kElementB, kHandleA}), pe::LabelNote::kAdded);
  EXPECT_EQ(book.Note({kCanvasA, kElementA, kHandleB}), pe::LabelNote::kAdded);
  EXPECT_EQ(book.Count(), kFourLabels);
  for (std::size_t i = kFourLabels; i < pe::kMaxLabels; ++i) EXPECT_EQ(book.Note({kCanvasFirstFiller + i, 1, 1}), pe::LabelNote::kAdded);
  EXPECT_EQ(book.Count(), pe::kMaxLabels);
  EXPECT_EQ(book.Note({kCanvasOverflow, 1, 1}), pe::LabelNote::kFull);
  EXPECT_EQ(book.Note(key), pe::LabelNote::kKnown);
  EXPECT_EQ(book.Count(), pe::kMaxLabels);
  EXPECT_EQ(book.At(0), key);
}

// ---- the capture tick (veilnet.cpp:1194 to 1199)

TEST(PauseEffectsRules, TheCaptureTickCountsAsRunningForOneSecondAfterItsCountMoved) {  // :1194
  pe::CaptureWatch watch;
  EXPECT_FALSE(watch.Look(0, kT0));  // no count: not ticking, whatever the time
  EXPECT_TRUE(watch.Look(kCount, kT0));
  EXPECT_TRUE(watch.Look(kCount, kT0 + pe::kCaptureTickWindowMs - kOneMs));
  EXPECT_FALSE(watch.Look(kCount, kT0 + pe::kCaptureTickWindowMs));
  EXPECT_TRUE(watch.Look(kCount + 1, kT0 + pe::kCaptureTickWindowMs + kOneMs));  // moved again: running again
  EXPECT_FALSE(watch.Look(0, kT0 + pe::kCaptureTickWindowMs + kTwoMs));
}

// ---- the RULES page's rows (veilnet.cpp:939, :2010)

TEST(PauseEffectsRules, ThePageIsDrawnOnTheFirstFrameAndThenOnlyWhenARuleOrACellChanged) {  // :939, :2010
  pe::State state;
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kOff, kT0), state), pe::StepKind::kRedrawPageTexts), 1u);
  EXPECT_EQ(Count(pe::Decide(Client(PauseState::kOff, kT0 + kOneMs), state), pe::StepKind::kRedrawPageTexts), 0u);
  pe::FrameInput applied = Client(PauseState::kOff, kT0 + kTwoMs);
  applied.rulesApplied = true;  // :939: after each `rules` the client applies, whether or not a cell changed
  EXPECT_EQ(Count(pe::Decide(applied, state), pe::StepKind::kRedrawPageTexts), 1u);
}

TEST(PauseEffectsRules, EachCellThePageIsMadeFromRedrawsIt) {  // PageTexts reads these five bytes
  using Setter = void (*)(pe::PageCells&);
  const std::array<Setter, kCellCount> setters = {
      [](pe::PageCells& c) { c.loadout = static_cast<std::uint8_t>(c.loadout + 1); },
      [](pe::PageCells& c) { c.series10 = static_cast<std::uint8_t>(c.series10 + 1); },
      [](pe::PageCells& c) { c.pointRate = static_cast<std::uint8_t>(c.pointRate + 1); },
      [](pe::PageCells& c) { c.payloadMap = static_cast<std::uint8_t>(c.payloadMap + 1); },
      [](pe::PageCells& c) { c.payloadSpeed = static_cast<std::uint8_t>(c.payloadSpeed + 1); },
  };
  for (std::size_t i = 0; i < setters.size(); ++i) {
    SCOPED_TRACE(i);
    pe::State state = Primed();
    pe::FrameInput in = Client(PauseState::kOff, kT0);
    setters[i](in.pageCells);
    EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRedrawPageTexts), 1u);
    EXPECT_EQ(state.pageDrawn, in.pageCells);
    EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRedrawPageTexts), 0u);
  }
}

TEST(PauseEffectsRules, TheServerRedrawsThePageToo) {
  pe::State state;
  EXPECT_EQ(Count(pe::Decide(Server(PauseState::kOff, kT0), state), pe::StepKind::kRedrawPageTexts), 1u);
}

// ---- the plan's room

TEST(PauseEffectsRules, TheBusiestFrameFitsThePlan) {
  // A client frame in the resuming state that has an announce due, says the first number, writes the PAUSE-allowed byte with its two
  // events, changes the label and redraws: 1 + 1 + 3 + 1 + 1 = 7 steps. (A transition frame sets the announce for 600 ms later, so it
  // has no announce due.)
  pe::State state;
  state.applied = PauseState::kResuming;
  state.countdownStartMs = kT0;  // the countdown began this very millisecond
  state.respawnSent = pe::kRespawnTries;
  state.possessionPokeAtMs = kT0;
  state.liveSinceMs = kT0 - pe::kPauseAllowedDelayMs;
  pe::FrameInput in = Client(PauseState::kResuming, kT0);
  in.matchLive = true;
  in.labelsWritable = true;
  in.pauseAllowed = false;
  in.rulesApplied = true;
  const pe::Plan plan = pe::Decide(in, state);
  EXPECT_EQ(plan.count, kSevenSteps);
  EXPECT_LE(plan.count, pe::kMaxSteps);
  EXPECT_EQ(Count(plan, pe::StepKind::kRaiseEvent), kThreeSteps);  // the countdown's five and the two PAUSE-allowed events
}

TEST(PauseEffectsRules, APlanThatIsFullTakesNoMoreStepsAndSaysSo) {
  pe::Plan plan;
  for (std::size_t i = 0; i < pe::kMaxSteps; ++i) EXPECT_TRUE(plan.Add(pe::Step{}));
  EXPECT_FALSE(plan.Add(pe::Step{}));
  EXPECT_EQ(plan.count, pe::kMaxSteps);
}

TEST(PauseEffectsRules, TheClockReadingBeforeAStartIsZeroElapsed) {
  EXPECT_EQ(pe::Since(kT0, kT0 + 1), 0u);
  EXPECT_EQ(pe::Since(kT0 + kFiveMs, kT0), kFiveMs);
}

// ---- the numbers VeilNet chose, each written once more here as its literal so a changed constant is seen (veilnet.cpp lines named)

TEST(PauseEffectsRules, TheNumbersAreTheOnesVeilNetUses) {
  constexpr int kVeilnetRespawnTries = 3;                  // :1447
  constexpr std::uint64_t kVeilnetSecondRespawnMs = 800;   // :1448
  constexpr std::uint64_t kVeilnetThirdRespawnMs = 2000;   // :1448
  constexpr std::uint64_t kVeilnetPokeMs = 600;            // :1593
  constexpr std::uint64_t kVeilnetPauseAllowedMs = 1000;   // :588
  constexpr std::uint64_t kVeilnetCaptureWindowMs = 1000;  // :1198
  constexpr int kVeilnetCountdownFrom = 5;                 // :1616
  constexpr std::uint64_t kVeilnetCountdownStepMs = 1000;  // :1616
  constexpr std::size_t kVeilnetLabelSlots = 8;            // :1145
  EXPECT_EQ(pe::kRespawnTries, kVeilnetRespawnTries);
  EXPECT_EQ(pe::kRespawnAfterMs[0], 0u);
  EXPECT_EQ(pe::kRespawnAfterMs[kSecondTry], kVeilnetSecondRespawnMs);
  EXPECT_EQ(pe::kRespawnAfterMs[kLastTry], kVeilnetThirdRespawnMs);
  EXPECT_EQ(pe::kPossessionPokeDelayMs, kVeilnetPokeMs);
  EXPECT_EQ(pe::kPauseAllowedDelayMs, kVeilnetPauseAllowedMs);
  EXPECT_EQ(pe::kCaptureTickWindowMs, kVeilnetCaptureWindowMs);
  EXPECT_EQ(pe::kCountdownFrom, kVeilnetCountdownFrom);
  EXPECT_EQ(pe::kCountdownStepMs, kVeilnetCountdownStepMs);
  EXPECT_EQ(pe::kMaxLabels, kVeilnetLabelSlots);
}

TEST(PauseEffectsRules, ACountdownAlreadyRunningSaysNothingWhileTheSessionIsNotThere) {  // :1614 (g_real_dispatch && g_netgame)
  pe::State state = Primed();
  state.applied = PauseState::kResuming;
  state.countdownStartMs = kT0;
  pe::FrameInput in = Client(PauseState::kResuming, kT0);
  in.sessionReady = false;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRaiseEvent), 0u);
  EXPECT_EQ(state.countdownSaid, pe::kCountdownFrom + 1);
  in.sessionReady = true;
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRaiseEvent), 1u);
}

TEST(PauseEffectsRules, TheFirstFrameDrawsThePageEvenWhenEveryCellReadsZero) {
  pe::State state;
  pe::FrameInput in = Client(PauseState::kOff, kT0);
  in.pageCells = pe::PageCells{};
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRedrawPageTexts), 1u);
  EXPECT_TRUE(state.pageDrawn.has_value());
  EXPECT_EQ(Count(pe::Decide(in, state), pe::StepKind::kRedrawPageTexts), 0u);
}
