// Tests of PAUSE's effects core (src/combat/match_control/pause_effects.h) on the fake edge (src/combat/tests/combat_host_fake.h) and a fake
// surface that records each effect it is asked for. The decisions are tested in pause_effects_rules_test.cpp; these cases test that the
// core runs a plan's steps in order, that a failed raise ends the frame's raises, and what each record carries.
#include "combat/match_control/pause_effects.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "combat/tests/combat_host_fake.h"

namespace mc = nevr_combat::match_control;
namespace pe = nevr_combat::match_control::pause_effects;
using mc::PauseState;
using mc::Role;
using nevr_combat::FakeHost;
using nevr_combat::LoggedRecord;
using nevr_combat::LogLevel;

static_assert(nevr_combat::CombatHost<FakeHost>);

namespace {

constexpr std::uint64_t kT0 = 100000;
constexpr std::uint64_t kOneMs = 1;
constexpr std::size_t kTwoCalls = 2;
constexpr std::size_t kThreeCalls = 3;
constexpr std::uint32_t kPointCount = 3;  // capture points the fake finds
constexpr std::uint32_t kLabelCount = 2;  // labels the fake writes
constexpr std::size_t kElevenFlips = 11;
constexpr std::size_t kSecondCall = 1;
constexpr std::size_t kThirdCall = 2;
constexpr std::size_t kFourthCall = 3;
constexpr std::size_t kFourCalls = 4;
constexpr std::uint8_t kQuarters = 4;

enum class CallKind { kRaise, kCapture, kWrite, kLabel, kRedraw, kLost };

struct Call {
  CallKind kind = CallKind::kRaise;
  std::uint64_t event = 0;
  bool ownCease = false;
  bool reset = false;
  bool announce = false;
  bool value = false;
  std::string text;
};

class FakeSurface final : public pe::PauseSurface {
 public:
  pe::FrameFacts facts;
  std::vector<Call> calls;
  pe::EffectResult raiseResult;     // what every RaiseEvent answers
  pe::EffectResult captureResult{pe::EffectStatus::kDone, kPointCount};
  pe::EffectResult labelResult{pe::EffectStatus::kDone, kLabelCount};
  std::size_t reads = 0;

  pe::FrameFacts Read() noexcept override {
    ++reads;
    return facts;
  }
  pe::EffectResult RaiseEvent(std::uint64_t event, bool ownCeaseFire) noexcept override {
    Call call;
    call.kind = CallKind::kRaise;
    call.event = event;
    call.ownCease = ownCeaseFire;
    calls.push_back(call);
    return raiseResult;
  }
  pe::EffectResult CapturePoints(bool reset, bool announce) noexcept override {
    Call call;
    call.kind = CallKind::kCapture;
    call.reset = reset;
    call.announce = announce;
    calls.push_back(call);
    return captureResult;
  }
  void WritePauseAllowed(bool value) noexcept override {
    Call call;
    call.kind = CallKind::kWrite;
    call.value = value;
    calls.push_back(call);
  }
  pe::EffectResult SetLabel(std::string_view text) noexcept override {
    Call call;
    call.kind = CallKind::kLabel;
    call.text = std::string(text);
    calls.push_back(call);
    return labelResult;
  }
  void RedrawPageTexts() noexcept override {
    Call call;
    call.kind = CallKind::kRedraw;
    calls.push_back(call);
  }
  void SessionLost() noexcept override {
    Call call;
    call.kind = CallKind::kLost;
    calls.push_back(call);
  }

  std::size_t Count(CallKind kind) const {
    std::size_t n = 0;
    for (const Call& call : calls) n += call.kind == kind ? 1 : 0;
    return n;
  }
};

std::string Field(const LoggedRecord& record, const std::string& key) {
  for (const auto& [name, value] : record.fields) {
    if (name == key) return value;
  }
  return "<absent>";
}

std::vector<const LoggedRecord*> Records(const FakeHost& host, const std::string& event) {
  std::vector<const LoggedRecord*> found;
  for (const LoggedRecord& record : host.logged) {
    if (record.event == event) found.push_back(&record);
  }
  return found;
}

pe::PageCells Cells() { return pe::PageCells{1, 0, kQuarters, 0, kQuarters}; }

// A frame's facts for a session that is there, a page that was drawn and nothing else going on.
pe::FrameFacts Facts(PauseState paused) {
  pe::FrameFacts facts;
  facts.paused = paused;
  facts.sessionReady = true;
  facts.pageCells = Cells();
  return facts;
}

}  // namespace

TEST(PauseEffectsCore, AServerPausingRaisesCeaseFireThenTheCapturePointsInThatOrderAndWritesTheRecords) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOn);
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.NoteRulesApplied();  // the first frame draws the page whatever
  core.Tick();
  EXPECT_EQ(surface.reads, 1u);
  ASSERT_EQ(surface.calls.size(), kThreeCalls);  // the two effects and the page redraw
  EXPECT_EQ(surface.calls[0].kind, CallKind::kRaise);
  EXPECT_EQ(surface.calls[0].event, pe::kEventCeaseFireOn);
  EXPECT_TRUE(surface.calls[0].ownCease);
  EXPECT_EQ(surface.calls[kSecondCall].kind, CallKind::kCapture);
  EXPECT_TRUE(surface.calls[kSecondCall].reset);
  EXPECT_TRUE(surface.calls[kSecondCall].announce);
  EXPECT_EQ(surface.calls[kThirdCall].kind, CallKind::kRedraw);

  const auto transitions = Records(host, "pause state changed");
  ASSERT_EQ(transitions.size(), 1u);
  EXPECT_EQ(transitions[0]->level, LogLevel::kInfo);
  EXPECT_EQ(Field(*transitions[0], "from"), "off");
  EXPECT_EQ(Field(*transitions[0], "to"), "on");
  EXPECT_EQ(Field(*transitions[0], "unlogged_before"), "0");
  const auto raised = Records(host, "pause event raised");
  ASSERT_EQ(raised.size(), 1u);
  EXPECT_EQ(raised[0]->level, LogLevel::kInfo);
  EXPECT_EQ(Field(*raised[0], "reason"), "cease_fire_on");
  EXPECT_EQ(Field(*raised[0], "event"), "cease_fire_on");
  EXPECT_EQ(Field(*raised[0], "number"), "0");
  const auto captures = Records(host, "pause capture points");
  ASSERT_EQ(captures.size(), 1u);
  EXPECT_EQ(Field(*captures[0], "reason"), "pause_began");
  EXPECT_EQ(Field(*captures[0], "reset"), "true");
  EXPECT_EQ(Field(*captures[0], "announce"), "true");
  EXPECT_EQ(Field(*captures[0], "count"), "3");
}

TEST(PauseEffectsCore, ARecordNeverCarriesAnEventHash) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOn);
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.Tick();
  for (const LoggedRecord& record : host.logged) {
    for (const auto& [name, value] : record.fields) EXPECT_EQ(value.find("0x"), std::string::npos) << record.event << " " << name;
  }
}

TEST(PauseEffectsCore, AClientUsesTheEdgesClockForTheRespawnTries) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOn);
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRaise), 1u);
  host.nowMs = kT0 + pe::kRespawnAfterMs[1] - kOneMs;
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRaise), 1u);
  host.nowMs = kT0 + pe::kRespawnAfterMs[1];
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRaise), kTwoCalls);
  const auto raised = Records(host, "pause event raised");
  ASSERT_EQ(raised.size(), kTwoCalls);
  EXPECT_EQ(Field(*raised[1], "reason"), "force_respawn_again");
  EXPECT_EQ(Field(*raised[1], "event"), "force_respawn");
  EXPECT_EQ(Field(*raised[1], "number"), "2");
}

TEST(PauseEffectsCore, TheClientsPauseAllowedWriteComesBeforeItsTwoEventsAndTheLabelAfter) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOff);
  surface.facts.matchLive = true;
  surface.facts.labelsWritable = true;
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();  // the match is live: the clock starts, and the page is drawn
  surface.calls.clear();
  host.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  core.Tick();
  ASSERT_EQ(surface.calls.size(), kFourCalls);
  EXPECT_EQ(surface.calls[0].kind, CallKind::kWrite);
  EXPECT_TRUE(surface.calls[0].value);
  EXPECT_EQ(surface.calls[kSecondCall].event, pe::kEventAllUpdateState);
  EXPECT_EQ(surface.calls[kThirdCall].event, pe::kEventAlignmentChanged);
  EXPECT_FALSE(surface.calls[kSecondCall].ownCease);
  EXPECT_EQ(surface.calls[kFourthCall].kind, CallKind::kLabel);
  EXPECT_EQ(surface.calls[kFourthCall].text, "PAUSE");
  const auto written = Records(host, "pause allowed changed");
  ASSERT_EQ(written.size(), 1u);
  EXPECT_EQ(Field(*written[0], "value"), "true");
  const auto label = Records(host, "pause label set");
  ASSERT_EQ(label.size(), 1u);
  EXPECT_EQ(label[0]->level, LogLevel::kDebug);
  EXPECT_EQ(Field(*label[0], "text"), "PAUSE");
  EXPECT_EQ(Field(*label[0], "labels"), "2");
}

TEST(PauseEffectsCore, AFailedRaiseDropsTheSessionEndsTheFramesRaisesAndStillRunsTheRest) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.raiseResult = pe::EffectResult{pe::EffectStatus::kFailed, 0};
  surface.facts = Facts(PauseState::kOff);
  surface.facts.matchLive = true;
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();
  host.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  surface.calls.clear();
  core.Tick();  // write, then the first event fails; the second is not raised
  EXPECT_EQ(surface.Count(CallKind::kWrite), 1u);
  EXPECT_EQ(surface.Count(CallKind::kRaise), 1u);
  EXPECT_EQ(surface.Count(CallKind::kLost), 1u);
  const auto warnings = Records(host, "pause effect not done");
  ASSERT_EQ(warnings.size(), 1u);
  EXPECT_EQ(warnings[0]->level, LogLevel::kWarning);
  EXPECT_EQ(Field(*warnings[0], "step"), "raise_event");
  EXPECT_EQ(Field(*warnings[0], "reason"), "pause_allowed");
  EXPECT_EQ(Field(*warnings[0], "event"), "all_update_state");
  EXPECT_EQ(Field(*warnings[0], "status"), "failed");
  EXPECT_EQ(Field(*warnings[0], "suppressed"), "0");
  EXPECT_NE(Field(*warnings[0], "consequence"), "<absent>");
  EXPECT_TRUE(Records(host, "pause event raised").empty());
}

TEST(PauseEffectsCore, AnUnavailableCallIsOneWarningAndDoesNotDropTheSession) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.raiseResult = pe::EffectResult{pe::EffectStatus::kUnavailable, 0};
  surface.facts = Facts(PauseState::kOn);
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kLost), 0u);
  const auto warnings = Records(host, "pause effect not done");
  ASSERT_EQ(warnings.size(), 1u);
  EXPECT_EQ(Field(*warnings[0], "status"), "unavailable");
  EXPECT_EQ(Field(*warnings[0], "event"), "force_respawn");
}

TEST(PauseEffectsCore, AnUnavailableCaptureCallAndAFailedLabelEachWarnOnceWithTheirStep) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.captureResult = pe::EffectResult{pe::EffectStatus::kUnavailable, 0};
  surface.labelResult = pe::EffectResult{pe::EffectStatus::kFailed, 0};
  surface.facts = Facts(PauseState::kOn);
  surface.facts.labelsWritable = true;
  surface.facts.matchLive = true;
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.Tick();  // the server's capture reset, unavailable
  const auto captureWarning = Records(host, "pause effect not done");
  ASSERT_EQ(captureWarning.size(), 1u);
  EXPECT_EQ(Field(*captureWarning[0], "step"), "capture_points");
  EXPECT_TRUE(Records(host, "pause capture points").empty());

  FakeHost clientHost;
  clientHost.nowMs = kT0;
  FakeSurface clientSurface;
  clientSurface.labelResult = pe::EffectResult{pe::EffectStatus::kFailed, 0};
  clientSurface.facts = Facts(PauseState::kOff);
  clientSurface.facts.labelsWritable = true;
  clientSurface.facts.matchLive = true;
  clientSurface.facts.pauseAllowed = true;
  pe::PauseEffects<FakeHost> client(clientHost, Role::kClient, clientSurface);
  client.Tick();  // the match was live for 0 ms: the byte goes to 0 and the label stays TEAM READY
  clientHost.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  clientSurface.facts.pauseAllowed = false;
  client.Tick();  // now the byte is wanted: the label PAUSE is set and fails
  const auto labelWarning = Records(clientHost, "pause effect not done");
  ASSERT_EQ(labelWarning.size(), 1u);
  EXPECT_EQ(Field(*labelWarning[0], "step"), "set_label");
  EXPECT_EQ(Field(*labelWarning[0], "status"), "failed");
  EXPECT_TRUE(Records(clientHost, "pause label set").empty());
}

TEST(PauseEffectsCore, ACaptureResetWithNoPointTickingIsInfoWithACountOfZeroAndNoWarning) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.captureResult = pe::EffectResult{pe::EffectStatus::kDone, 0};
  surface.facts = Facts(PauseState::kOn);
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.Tick();
  const auto captures = Records(host, "pause capture points");
  ASSERT_EQ(captures.size(), 1u);
  EXPECT_EQ(Field(*captures[0], "count"), "0");
  EXPECT_TRUE(Records(host, "pause effect not done").empty());
}

TEST(PauseEffectsCore, TheStateChangeRecordIsBoundedAndTheNextOneCountsWhatWasNotWritten) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  for (std::size_t i = 0; i < kElevenFlips; ++i) {
    surface.facts = Facts((i & 1) == 0 ? PauseState::kOn : PauseState::kOff);
    core.Tick();
  }
  const auto written = Records(host, "pause state changed");
  EXPECT_EQ(written.size(), mc::kRecordsPerWindow);
  host.nowMs = kT0 + mc::kRecordWindowMs;
  surface.facts = Facts(PauseState::kOff);  // the eleventh flip left it on
  core.Tick();
  const auto after = Records(host, "pause state changed");
  ASSERT_EQ(after.size(), mc::kRecordsPerWindow + 1);
  EXPECT_EQ(Field(*after.back(), "unlogged_before"), "1");
}

TEST(PauseEffectsCore, TheWarningsShareOneBoundAndCountWhatTheyDropped) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.raiseResult = pe::EffectResult{pe::EffectStatus::kUnavailable, 0};
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);  // a server raises the cease-fire event at each flip
  for (std::size_t i = 0; i < kElevenFlips; ++i) {
    surface.facts = Facts((i & 1) == 0 ? PauseState::kOn : PauseState::kOff);
    core.Tick();
  }
  EXPECT_EQ(Records(host, "pause effect not done").size(), mc::kRecordsPerWindow);
  host.nowMs = kT0 + mc::kRecordWindowMs;
  surface.facts = Facts(PauseState::kOff);
  core.Tick();
  const auto after = Records(host, "pause effect not done");
  ASSERT_EQ(after.size(), mc::kRecordsPerWindow + 1);
  EXPECT_EQ(Field(*after.back(), "suppressed"), "1");
}

TEST(PauseEffectsCore, ARulesApplyRedrawsThePageOnceAndTheFirstFrameDrawsItToo) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOff);
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRedraw), 1u);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRedraw), 1u);
  core.NoteRulesApplied();
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRedraw), kTwoCalls);
  core.Tick();  // the flag was taken by that frame
  EXPECT_EQ(surface.Count(CallKind::kRedraw), kTwoCalls);
  EXPECT_EQ(Records(host, "page texts redrawn").size(), kTwoCalls);
}

TEST(PauseEffectsCore, ACellTheRowsAreMadeFromChangingRedrawsThePageAndTheQueuedFlagSelectsTheLabel) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOff);
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRedraw), 1u);
  surface.facts.pageCells.pointRate = static_cast<std::uint8_t>(kQuarters + 1);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRedraw), kTwoCalls);

  FakeSurface queuedSurface;
  queuedSurface.facts = Facts(PauseState::kOff);
  queuedSurface.facts.matchLive = true;
  queuedSurface.facts.labelsWritable = true;
  queuedSurface.facts.pauseAllowed = true;
  queuedSurface.facts.pauseQueued = true;
  FakeHost queuedHost;
  queuedHost.nowMs = kT0;
  pe::PauseEffects<FakeHost> queued(queuedHost, Role::kClient, queuedSurface);
  queued.Tick();  // the match was live for 0 ms: the byte is written 0 and the label is TEAM READY
  queuedHost.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  queuedSurface.facts.pauseAllowed = false;
  queued.Tick();
  bool sawQueued = false;
  for (const Call& call : queuedSurface.calls) sawQueued = sawQueued || (call.kind == CallKind::kLabel && call.text == "QUEUED");
  EXPECT_TRUE(sawQueued);
}

TEST(PauseEffectsCore, TheServerNeverRunsAClientEffect) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOff);
  surface.facts.matchLive = true;
  surface.facts.labelsWritable = true;
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.Tick();
  host.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kWrite), 0u);
  EXPECT_EQ(surface.Count(CallKind::kLabel), 0u);
  EXPECT_EQ(surface.Count(CallKind::kRaise), 0u);
}

TEST(PauseEffectsCore, AFrameWithNoSessionDoesNothingOfTheTransition) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOn);
  surface.facts.sessionReady = false;
  pe::PauseEffects<FakeHost> core(host, Role::kServer, surface);
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRaise), 0u);
  EXPECT_EQ(surface.Count(CallKind::kCapture), 0u);
  EXPECT_TRUE(Records(host, "pause state changed").empty());
  surface.facts.sessionReady = true;
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kRaise), 1u);
}

TEST(PauseEffectsCore, ALabelIsNotSetWhenTheSurfaceSaysItCannotAndTheByteTheSurfaceReadIsTheOneUsed) {
  FakeHost host;
  host.nowMs = kT0;
  FakeSurface surface;
  surface.facts = Facts(PauseState::kOff);
  surface.facts.matchLive = true;
  surface.facts.pauseAllowed = true;  // already written, and the match has been live (from this very frame) for 0 ms
  pe::PauseEffects<FakeHost> core(host, Role::kClient, surface);
  core.Tick();  // the clock starts: the byte is wanted 0, so it is written 0
  EXPECT_EQ(surface.Count(CallKind::kWrite), 1u);
  surface.calls.clear();
  host.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  surface.facts.pauseAllowed = true;  // the byte reads as wanted now: nothing to write
  surface.facts.labelsWritable = false;
  core.Tick();
  EXPECT_EQ(surface.Count(CallKind::kWrite), 0u);
  EXPECT_EQ(surface.Count(CallKind::kLabel), 0u);
}
