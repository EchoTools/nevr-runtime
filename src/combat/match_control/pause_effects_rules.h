#pragma once

// The decisions of PAUSE's game-thread effects (docs/quest/combat/pause_effects.md; the component's core is pause_effects.h and its PC
// binding src/runtime/combat/bindings/pause_effects.cpp): what each machine does to the game, once a frame, from the PAUSE state it holds.
// Server: the game's own cease fire, and the capture points made neutral. Client: its player back to the war room, the countdown voice,
// the capture points announced again, the PAUSE-allowed byte, and the TEAM READY / PAUSE / UNPAUSE / QUEUED label.
//
// Re-expressed from VeilNet's ApplyPause (src/runtime/combat/veilnet.cpp, read at release/v6.20.0 492e4620e; the line of each rule is
// named at it) and from the RULES page's redraw after a `rules` apply (Handle's 'G' branch, veilnet.cpp:939), read and not copied. Every
// claim of EchoCombat's about what a game event or a mailbox byte MEANS is its claim, unconfirmed here: an event's name is the name veilnet.cpp
// gives its hash, the 3 respawn tries and their times are its choice ("it missed 1 in 2", veilnet.cpp:1586, :1445), and the 1 s delay of
// the PAUSE-allowed byte is its choice. This file decides when each is done; it does not say any of them is right.
//
// Pure: the standard library and the two headers below. It reads no game memory, holds no clock (the time is an input) and writes no log
// line: a Plan carries the reason token each step is logged with. The state it keeps between frames is State.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "combat/match_control/match_control_announce_rules.h"
#include "combat/match_control/match_control_messages_rules.h"
#include "combat/match_control/match_control_state.h"

namespace nevr_combat::match_control::pause_effects {

// ---- the game's events (each hash is the one veilnet.cpp names; the test ties each to its name through CSymbol64Hash)

inline constexpr std::uint64_t kEventCeaseFireOn = 0x16ec52a8762f90b1ULL;   // nevt_to_server_enable_combat_cease_fire (veilnet.cpp:1137)
inline constexpr std::uint64_t kEventCeaseFireOff = 0xfd8c151be6f7f309ULL;  // nevt_to_server_disable_combat_cease_fire (veilnet.cpp:1138)
inline constexpr std::uint64_t kEventForceRespawn = 0x9b38d87edfd3c576ULL;  // nevt_force_respawn (veilnet.cpp:1139)
inline constexpr std::uint64_t kEventAllUpdateState = 0x2bcc9f98038227ffULL;     // nevt_all_update_state (veilnet.cpp:589)
inline constexpr std::uint64_t kEventAlignmentChanged = 0x48f6befc619771a8ULL;   // delegate_onlobbymemberalignmentchanged (veilnet.cpp:590)

/// The capture points' own event, raised through DispatchComponentEvent and not through the session (veilnet.cpp:1210).
inline constexpr std::uint64_t kEventPossessionChanged = 0xea580f491680c6e0ULL;  // delegate_OnPossessionChanged

// ---- the countdown voice (veilnet.cpp:1443)

/// The server ends the resuming state kResumeMs (5 s) after it began (match_control_state.h); the voice counts that many steps.
inline constexpr int kCountdownFrom = 5;
inline constexpr std::uint64_t kCountdownStepMs = 1000;
static_assert(static_cast<std::uint64_t>(kCountdownFrom) * kCountdownStepMs == kResumeMs, "the countdown fills the resume state");

/// Index n (1 to kCountdownFrom) is the line said at n; index 0 is unused. Names evt_vo_anc_countdown_01 to _05, as veilnet.cpp says.
inline constexpr std::array<std::uint64_t, kCountdownFrom + 1> kCountdownEvents = {
    0, 0x4ca52f26bec0d5a3ULL, 0x4ca52f26bec0d5a0ULL, 0x4ca52f26bec0d5a1ULL, 0x4ca52f26bec0d5a6ULL, 0x4ca52f26bec0d5a7ULL};

// ---- the war-room respawn (veilnet.cpp:1445 to 1448)

inline constexpr int kRespawnTries = 3;
/// Entry i is how long after the pause began the raise number i + 1 is made; entry 0 is the raise made at the transition itself.
inline constexpr std::array<std::uint64_t, kRespawnTries> kRespawnAfterMs = {0, 800, 2000};

// ---- the capture points (veilnet.cpp:1593, :1610)

/// The client announces the capture points this long after a pause state begins, once the server's reset is here.
inline constexpr std::uint64_t kPossessionPokeDelayMs = 600;
/// The capture tick counts as running while its count moved within this long (veilnet.cpp:1198).
inline constexpr std::uint64_t kCaptureTickWindowMs = 1000;

// ---- the PAUSE-allowed byte (veilnet.cpp:587, :1626 to 1641)

/// The mailbox byte +0x35 reads 1 this long after the match went live (+0x2F), and 0 when it is not live.
inline constexpr std::uint64_t kPauseAllowedDelayMs = 1000;

// ---- the label (veilnet.cpp:1644, :1166 to 1174)

inline constexpr std::string_view kLabelTeamReady = "TEAM READY";
inline constexpr std::string_view kLabelPause = "PAUSE";
inline constexpr std::string_view kLabelUnpause = "UNPAUSE";
inline constexpr std::string_view kLabelQueued = "QUEUED";

/// The label the podium's button shows (veilnet.cpp:1644): TEAM READY until the match has been live for kPauseAllowedDelayMs, then
/// UNPAUSE while paused (PAUSE ON), else QUEUED while a pause is queued, else PAUSE. The resuming state shows PAUSE, as veilnet.cpp does.
inline constexpr std::string_view LabelFor(bool pauseAllowed, PauseState paused, bool queued) {
  if (!pauseAllowed) return kLabelTeamReady;
  if (paused == PauseState::kOn) return kLabelUnpause;
  return queued ? kLabelQueued : kLabelPause;
}

/// A text the game is asked to draw (veilnet.cpp FilterSetText, :1166): the podium writes TEAM READY again after its own redraws, and
/// the label shown replaces it. A write of the effects' own (`ownWrite`) is never replaced, and any other text is left alone.
inline constexpr bool IsReadyLabelWrite(std::string_view written, bool ownWrite) { return !ownWrite && written == kLabelTeamReady; }
inline constexpr std::string_view TextToDraw(std::string_view written, std::string_view shown, bool ownWrite) {
  return IsReadyLabelWrite(written, ownWrite) && shown != kLabelTeamReady ? shown : written;
}

/// The word a record carries for an event of these effects, never its hash (docs/standards/logging.md Category I): the event's name
/// without its prefix, or "unknown" for a hash that is none of them.
inline constexpr std::string_view EventWord(std::uint64_t event) {
  if (event == kEventCeaseFireOn) return "cease_fire_on";
  if (event == kEventCeaseFireOff) return "cease_fire_off";
  if (event == kEventForceRespawn) return "force_respawn";
  if (event == kEventAllUpdateState) return "all_update_state";
  if (event == kEventAlignmentChanged) return "alignment_changed";
  if (event == kEventPossessionChanged) return "possession_changed";
  for (std::size_t n = 1; n < kCountdownEvents.size(); ++n) {
    if (event == kCountdownEvents[n]) return "countdown";
  }
  return "unknown";
}

/// The labels the effects write to: each place the game wrote "TEAM READY" (veilnet.cpp:1144 to 1173, at most 8, each once).
struct LabelKey {
  std::uint64_t canvas = 0;
  std::uint64_t element = 0;
  std::uint32_t handle = 0;
  bool operator==(const LabelKey&) const = default;
};
inline constexpr std::size_t kMaxLabels = 8;
enum class LabelNote : std::uint8_t { kAdded, kKnown, kFull };

class LabelBook {
 public:
  LabelNote Note(const LabelKey& key) {
    for (std::size_t i = 0; i < count_; ++i) {
      if (labels_[i] == key) return LabelNote::kKnown;
    }
    if (count_ >= kMaxLabels) return LabelNote::kFull;
    labels_[count_++] = key;
    return LabelNote::kAdded;
  }
  std::size_t Count() const { return count_; }
  const LabelKey& At(std::size_t i) const { return labels_[i]; }

 private:
  std::array<LabelKey, kMaxLabels> labels_{};
  std::size_t count_ = 0;
};

// ---- the capture tick (veilnet.cpp CaptureTicking, :1194)

/// Whether the capture tick ran in the last kCaptureTickWindowMs: its running count moved, and was not 0. `Look` is called with the count
/// and the time each time the tick is read; the window is measured from the last look that saw the count move.
class CaptureWatch {
 public:
  bool Look(std::uint64_t count, std::uint64_t nowMs) {
    if (count != seen_) {
      seen_ = count;
      movedAtMs_ = nowMs;
    }
    return count != 0 && nowMs - movedAtMs_ < kCaptureTickWindowMs;
  }

 private:
  std::uint64_t seen_ = 0;
  std::uint64_t movedAtMs_ = 0;
};

// ---- the RULES page's rows (veilnet.cpp PageTexts, :548; the redraw after a `rules` apply, :939)

/// The mailbox bytes the page's texts are made from: LOADOUTS (+0x11), SERIES-10 ONLY (+0x2C), POINT RATE (+0x2D), the payload-map byte
/// (+0x30) and PAYLOAD SPEED (+0x31).
struct PageCells {
  std::uint8_t loadout = 0;
  std::uint8_t series10 = 0;
  std::uint8_t pointRate = 0;
  std::uint8_t payloadMap = 0;
  std::uint8_t payloadSpeed = 0;
  bool operator==(const PageCells&) const = default;
};

// ---- one frame

/// One effect the game is asked for. The core runs a Plan's steps in order and logs each with its `reason`.
enum class StepKind : std::uint8_t {
  kRaiseEvent,         // DispatchEventToSession(session, event)
  kCapturePoints,      // each capture point of the ticking capture system: reset it (server) and/or announce its possession
  kWritePauseAllowed,  // the mailbox byte +0x35 := value
  kSetLabel,           // every known TEAM READY label := text
  kRedrawPageTexts,    // the RULES page's rows, from the mailbox
};

struct Step {
  StepKind kind = StepKind::kRaiseEvent;
  std::uint64_t event = 0;     // kRaiseEvent
  bool ownCeaseFire = false;   // kRaiseEvent: the cease-fire event of these effects, which a cease-fire filter must let through (veilnet.cpp:1579)
  bool reset = false;          // kCapturePoints: make each point neutral (the server's)
  bool announce = false;       // kCapturePoints: raise OnPossessionChanged for each point
  bool value = false;          // kWritePauseAllowed
  std::string_view text;       // kSetLabel
  std::string_view reason;     // the token the record carries
  int number = 0;              // the respawn try or the countdown number, when the reason has one
};

struct Transition {
  PauseState from = PauseState::kOff;
  PauseState to = PauseState::kOff;
};

/// The most steps one frame can plan: the transition (2), the second respawn try (1), the possession announce (1), the countdown (1), the
/// PAUSE-allowed write and its two events (3), the label (1) and the redraw (1) is 10; a test builds that frame.
inline constexpr std::size_t kMaxSteps = 10;

struct Plan {
  std::array<Step, kMaxSteps> steps{};
  std::size_t count = 0;
  std::optional<Transition> transition;  // set when this frame began a new PAUSE state

  bool Add(const Step& step) {
    if (count >= kMaxSteps) return false;
    steps[count++] = step;
    return true;
  }
};

/// The reason tokens (the `reason` field of a record).
inline constexpr std::string_view kReasonCeaseFireOn = "cease_fire_on";
inline constexpr std::string_view kReasonCeaseFireOff = "cease_fire_off";
inline constexpr std::string_view kReasonPauseBegan = "pause_began";
inline constexpr std::string_view kReasonForceRespawn = "force_respawn";
inline constexpr std::string_view kReasonForceRespawnAgain = "force_respawn_again";
inline constexpr std::string_view kReasonCountdown = "countdown";
inline constexpr std::string_view kReasonPossessionAnnounce = "possession_announce";
inline constexpr std::string_view kReasonPauseAllowed = "pause_allowed";
inline constexpr std::string_view kReasonLabel = "label";
inline constexpr std::string_view kReasonPageTexts = "page_texts";

/// What one frame is told.
struct FrameInput {
  Role role = Role::kClient;
  PauseState paused = PauseState::kOff;  // the state that applies: the server's own, the client's shown byte (+0x2E)
  bool sessionReady = false;             // the game's net game is known and events can be raised (veilnet.cpp `g_real_dispatch && g_netgame`)
  bool matchLive = false;                // +0x2F
  bool pauseAllowed = false;             // +0x35 as it reads now
  bool pauseQueued = false;              // +0x34
  bool labelsWritable = false;           // the game's SetText is reachable (veilnet.cpp `g_real_settext`)
  PageCells pageCells;
  bool rulesApplied = false;             // a `rules` message was applied since the last frame
  std::uint64_t nowMs = 0;
};

/// What the rules keep between frames (veilnet.cpp g_pause_applied, g_respawn_*, g_countdown_*, g_possession_poke_at, g_live_since,
/// g_ready_shown).
struct State {
  PauseState applied = PauseState::kOff;
  std::uint64_t respawnStartedMs = 0;
  int respawnSent = kRespawnTries;  // kRespawnTries: none pending
  std::uint64_t countdownStartMs = 0;
  int countdownSaid = kCountdownFrom + 1;  // the last number said; kCountdownFrom + 1: none yet
  std::optional<std::uint64_t> possessionPokeAtMs;
  std::optional<std::uint64_t> liveSinceMs;
  std::string_view labelShown = kLabelTeamReady;
  std::optional<PageCells> pageDrawn;
};

/// A time since `startMs`: 0 when the clock reads before it, which an unsigned subtraction would turn into a huge number.
inline constexpr std::uint64_t Since(std::uint64_t nowMs, std::uint64_t startMs) { return nowMs >= startMs ? nowMs - startMs : 0; }

inline Step RaiseStep(std::uint64_t event, bool ownCeaseFire, std::string_view reason, int number = 0) {
  Step step;
  step.kind = StepKind::kRaiseEvent;
  step.event = event;
  step.ownCeaseFire = ownCeaseFire;
  step.reason = reason;
  step.number = number;
  return step;
}

inline Step CaptureStep(bool reset, bool announce, std::string_view reason) {
  Step step;
  step.kind = StepKind::kCapturePoints;
  step.reset = reset;
  step.announce = announce;
  step.reason = reason;
  return step;
}

/// Decides one frame: the steps to run, in the order veilnet.cpp ApplyPause runs them, and the new state. `state` is updated as veilnet.cpp
/// updates its globals, whether or not the caller then manages to run each step.
inline Plan Decide(const FrameInput& in, State& state) {
  Plan plan;
  const bool server = in.role == Role::kServer;

  // veilnet.cpp:1573 to 1597: a new PAUSE state, once the game's session is there to raise events in.
  if (in.paused != state.applied && in.sessionReady) {
    const PauseState was = state.applied;
    state.applied = in.paused;
    plan.transition = Transition{was, in.paused};
    if (server) {
      if ((was == PauseState::kOff) != (in.paused == PauseState::kOff)) {  // :1578
        const bool on = in.paused != PauseState::kOff;
        plan.Add(RaiseStep(on ? kEventCeaseFireOn : kEventCeaseFireOff, true, on ? kReasonCeaseFireOn : kReasonCeaseFireOff));
      }
      if (in.paused != PauseState::kOff) plan.Add(CaptureStep(true, true, kReasonPauseBegan));  // :1583, also when the countdown starts
    } else if (in.paused == PauseState::kOn) {  // :1584
      plan.Add(RaiseStep(kEventForceRespawn, false, kReasonForceRespawn, 1));
      state.respawnStartedMs = in.nowMs;
      state.respawnSent = 1;
    } else if (in.paused == PauseState::kResuming) {  // :1588
      state.countdownStartMs = in.nowMs;
      state.countdownSaid = kCountdownFrom + 1;
    }
    if (!server && in.paused != PauseState::kOff) state.possessionPokeAtMs = in.nowMs + kPossessionPokeDelayMs;  // :1593
  }

  // :1600 to 1609: the war room again, at the times of kRespawnAfterMs, while the pause holds.
  if (!server && in.paused == PauseState::kOn && state.respawnSent < kRespawnTries && in.sessionReady &&
      Since(in.nowMs, state.respawnStartedMs) >= kRespawnAfterMs[static_cast<std::size_t>(state.respawnSent)]) {
    ++state.respawnSent;
    plan.Add(RaiseStep(kEventForceRespawn, false, kReasonForceRespawnAgain, state.respawnSent));
  }

  // :1610 to 1613: the capture points announced to the client's point script.
  if (!server && state.possessionPokeAtMs && in.nowMs >= *state.possessionPokeAtMs) {
    state.possessionPokeAtMs.reset();
    plan.Add(CaptureStep(false, true, kReasonPossessionAnnounce));
  }

  // :1614 to 1625: 5 at once, then one a second.
  if (!server && in.paused == PauseState::kResuming && in.sessionReady) {
    const std::uint64_t steps = Since(in.nowMs, state.countdownStartMs) / kCountdownStepMs;
    if (steps < static_cast<std::uint64_t>(kCountdownFrom)) {
      const int left = kCountdownFrom - static_cast<int>(steps);
      if (left >= 1 && left < state.countdownSaid) {
        state.countdownSaid = left;
        plan.Add(RaiseStep(kCountdownEvents[static_cast<std::size_t>(left)], false, kReasonCountdown, left));
      }
    }
  }

  // :1626 to 1642: the PAUSE-allowed byte follows the match going live, after kPauseAllowedDelayMs.
  bool allowed = in.pauseAllowed;
  if (!server && in.sessionReady) {
    if (!in.matchLive) {
      state.liveSinceMs.reset();
    } else if (!state.liveSinceMs) {
      state.liveSinceMs = in.nowMs;
    }
    const bool want = state.liveSinceMs && Since(in.nowMs, *state.liveSinceMs) >= kPauseAllowedDelayMs;
    if (want != in.pauseAllowed) {
      allowed = want;
      Step write;
      write.kind = StepKind::kWritePauseAllowed;
      write.value = want;
      write.reason = kReasonPauseAllowed;
      plan.Add(write);
      plan.Add(RaiseStep(kEventAllUpdateState, false, kReasonPauseAllowed));
      plan.Add(RaiseStep(kEventAlignmentChanged, false, kReasonPauseAllowed));
    }
  }

  // :1643 to 1655: the label, from the byte as this frame left it.
  if (!server && in.labelsWritable) {
    const std::string_view want = LabelFor(allowed, in.paused, in.pauseQueued);
    if (want != state.labelShown) {
      state.labelShown = want;
      Step label;
      label.kind = StepKind::kSetLabel;
      label.text = want;
      label.reason = kReasonLabel;
      plan.Add(label);
    }
  }

  // veilnet.cpp:939 (a client applied the server's `rules`) and :2010: the RULES page's rows are made again. Cat redraws only at those two
  // places; here a frame also redraws when the bytes the rows are made from changed, and once on the first frame (the redraw is a pure
  // function of the mailbox, so a second one writes the same rows).
  if (in.rulesApplied || !state.pageDrawn || *state.pageDrawn != in.pageCells) {
    state.pageDrawn = in.pageCells;
    Step redraw;
    redraw.kind = StepKind::kRedrawPageTexts;
    redraw.reason = kReasonPageTexts;
    plan.Add(redraw);
  }
  return plan;
}

}  // namespace nevr_combat::match_control::pause_effects
