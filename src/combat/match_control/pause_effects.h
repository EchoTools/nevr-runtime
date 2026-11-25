#pragma once

// PAUSE's game-thread effects, written against the combat core's port (combat/combat_host.h) and one surface of its own
// (docs/quest/combat/pause_effects.md; docs/adr/0050-combat-message-schema.md section 10). Once a frame the core reads the surface's facts
// (the PAUSE state the machine holds, the match-live byte, +0x34 and +0x35, the page's cells), asks pause_effects_rules.h what to do, does
// it through the surface and writes one bounded record for each effect.
//
// Re-expressed from VeilNet's ApplyPause (src/runtime/combat/veilnet.cpp), read and not copied; the decisions are the rules header's and
// the core holds none beyond the order in which it runs them.
//
// This is the core, not an edge: it names no platform and no game address. The port supplies the clock and the log; the surface supplies
// what only the game can do, and the PC binding (src/runtime/combat/bindings/pause_effects.cpp) implements it.
//
// Inert: nothing in the runtime constructs a PauseEffects until the cutover seam that removes VeilNet's PAUSE path does (brief 19
// step B2).
//
// Threads: every call is made on the game thread, as the port requires; the class holds no lock.

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "combat/combat_host.h"
#include "combat/match_control/pause_effects_rules.h"

namespace nevr_combat::match_control::pause_effects {

/// What an effect did. kUnavailable: the game call is not usable on this machine (its address did not check out). kFailed: the call was
/// made and did not complete. A call that had nothing to do (no capture point is ticking) is kDone with a count of 0.
enum class EffectStatus : std::uint8_t { kDone, kUnavailable, kFailed };

struct EffectResult {
  EffectStatus status = EffectStatus::kDone;
  std::uint32_t count = 0;  // the capture points handled, or the labels written
};

/// The facts of one frame that only the game holds.
struct FrameFacts {
  PauseState paused = PauseState::kOff;
  bool sessionReady = false;
  bool matchLive = false;
  bool pauseAllowed = false;
  bool pauseQueued = false;
  bool labelsWritable = false;
  PageCells pageCells;
};

/// What only the game can do, handed in so the core reads and writes no game memory.
class PauseSurface {
 public:
  virtual ~PauseSurface() = default;
  virtual FrameFacts Read() noexcept = 0;
  /// DispatchEventToSession(session, event). `ownCeaseFire` marks the cease-fire event of these effects, which a cease-fire filter lets through.
  virtual EffectResult RaiseEvent(std::uint64_t event, bool ownCeaseFire) noexcept = 0;
  /// Each capture point of the ticking capture system: reset it and/or raise OnPossessionChanged for it.
  virtual EffectResult CapturePoints(bool reset, bool announce) noexcept = 0;
  /// The mailbox byte +0x35.
  virtual void WritePauseAllowed(bool value) noexcept = 0;
  /// Every known TEAM READY label.
  virtual EffectResult SetLabel(std::string_view text) noexcept = 0;
  /// The RULES page's rows, from the mailbox.
  virtual void RedrawPageTexts() noexcept = 0;
  /// A raise failed: the surface forgets the game's session until it is seen again.
  virtual void SessionLost() noexcept = 0;
};

namespace effects_detail {

inline constexpr std::string_view kStepRaise = "raise_event";
inline constexpr std::string_view kStepCapture = "capture_points";
inline constexpr std::string_view kStepWrite = "write_pause_allowed";
inline constexpr std::string_view kStepLabel = "set_label";

inline constexpr std::size_t kNumberChars = 32;
using Number = std::array<char, kNumberChars>;

inline std::string_view Text(Number& buffer, std::uint64_t value) {
  const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  return std::string_view(buffer.data(), static_cast<std::size_t>(result.ptr - buffer.data()));
}

inline const char* Flag(bool value) { return value ? "true" : "false"; }

inline const char* StatusWord(EffectStatus status) {
  switch (status) {
    case EffectStatus::kDone: return "done";
    case EffectStatus::kUnavailable: return "unavailable";
    case EffectStatus::kFailed: return "failed";
  }
  return "unknown";
}

}  // namespace effects_detail

template <CombatHost H>
class PauseEffects {
 public:
  PauseEffects(H& host, Role role, PauseSurface& surface) : host_(host), role_(role), surface_(surface) {}

  /// A `rules` message was applied to the mailbox (the match-control messages' sink calls this): the page's rows are made again.
  void NoteRulesApplied() noexcept { rulesApplied_ = true; }

  /// Once per frame, on the game thread.
  void Tick() noexcept {
    const FrameFacts facts = surface_.Read();
    FrameInput in;
    in.role = role_;
    in.paused = facts.paused;
    in.sessionReady = facts.sessionReady;
    in.matchLive = facts.matchLive;
    in.pauseAllowed = facts.pauseAllowed;
    in.pauseQueued = facts.pauseQueued;
    in.labelsWritable = facts.labelsWritable;
    in.pageCells = facts.pageCells;
    in.rulesApplied = rulesApplied_;
    in.nowMs = host_.NowMs();
    rulesApplied_ = false;

    const Plan plan = Decide(in, state_);
    if (plan.transition) LogTransition(*plan.transition);
    bool sessionLost = false;
    for (std::size_t i = 0; i < plan.count; ++i) {
      const Step& step = plan.steps[i];
      switch (step.kind) {
        case StepKind::kRaiseEvent:
          if (sessionLost) break;  // a failed raise ends this frame's raises, as VeilNet's fault ends its block
          sessionLost = !RunRaise(step);
          break;
        case StepKind::kCapturePoints: RunCapture(step); break;
        case StepKind::kWritePauseAllowed: RunWrite(step); break;
        case StepKind::kSetLabel: RunLabel(step); break;
        case StepKind::kRedrawPageTexts: RunRedraw(step); break;
      }
    }
  }

  const State& CurrentState() const { return state_; }

 private:
  enum Bound : std::size_t { kBoundTransition, kBoundRaise, kBoundCapture, kBoundWrite, kBoundWarning, kBoundCount };

  /// True when the record is written now; `*unlogged` is the count of the ones this kind did not write since.
  bool Take(Bound bound, std::uint64_t* unlogged) { return bounds_[bound].Take(host_.NowMs(), unlogged); }

  void LogTransition(const Transition& transition) {
    using namespace effects_detail;
    std::uint64_t unlogged = 0;
    if (!Take(kBoundTransition, &unlogged)) return;
    Number unloggedText;
    const LogField fields[] = {{"from", detail::PauseWord(transition.from)},
                               {"to", detail::PauseWord(transition.to)},
                               {"unlogged_before", Text(unloggedText, unlogged)},
                               {"consequence", "the game-thread effects of the new state are due this frame"}};
    host_.Log(LogRecord{LogLevel::kInfo, "pause state changed", fields});
  }

  void LogNotDone(std::string_view step, std::string_view reason, std::string_view event, EffectStatus status) {
    using namespace effects_detail;
    std::uint64_t suppressed = 0;
    if (!Take(kBoundWarning, &suppressed)) return;
    Number suppressedText;
    const LogField fields[] = {
        {"step", step},
        {"reason", reason},
        {"event", event},
        {"status", StatusWord(status)},
        {"suppressed", Text(suppressedText, suppressed)},
        {"consequence", status == EffectStatus::kFailed
                            ? "the rest of this frame's raises are skipped and the game's session is looked for again"
                            : "the game call is not usable on this build, so this effect of PAUSE does nothing"}};
    host_.Log(LogRecord{LogLevel::kWarning, "pause effect not done", fields});
  }

  /// False when the raise failed and the frame's remaining raises are to be skipped.
  bool RunRaise(const Step& step) {
    using namespace effects_detail;
    const EffectResult result = surface_.RaiseEvent(step.event, step.ownCeaseFire);
    if (result.status != EffectStatus::kDone) {
      LogNotDone(kStepRaise, step.reason, EventWord(step.event), result.status);
      if (result.status == EffectStatus::kFailed) {
        surface_.SessionLost();
        return false;
      }
      return true;
    }
    std::uint64_t unlogged = 0;
    if (!Take(kBoundRaise, &unlogged)) return true;
    Number numberText, unloggedText;
    const LogField fields[] = {{"reason", step.reason},
                               {"event", EventWord(step.event)},
                               {"number", Text(numberText, static_cast<std::uint64_t>(step.number))},
                               {"unlogged_before", Text(unloggedText, unlogged)}};
    host_.Log(LogRecord{LogLevel::kInfo, "pause event raised", fields});
    return true;
  }

  void RunCapture(const Step& step) {
    using namespace effects_detail;
    const EffectResult result = surface_.CapturePoints(step.reset, step.announce);
    if (result.status != EffectStatus::kDone) {
      LogNotDone(kStepCapture, step.reason, "none", result.status);
      return;
    }
    std::uint64_t unlogged = 0;
    if (!Take(kBoundCapture, &unlogged)) return;
    Number countText, unloggedText;
    const LogField fields[] = {{"reason", step.reason},
                               {"reset", Flag(step.reset)},
                               {"announce", Flag(step.announce)},
                               {"count", Text(countText, result.count)},
                               {"unlogged_before", Text(unloggedText, unlogged)}};
    host_.Log(LogRecord{LogLevel::kInfo, "pause capture points", fields});
  }

  void RunWrite(const Step& step) {
    using namespace effects_detail;
    surface_.WritePauseAllowed(step.value);
    std::uint64_t unlogged = 0;
    if (!Take(kBoundWrite, &unlogged)) return;
    Number unloggedText;
    const LogField fields[] = {{"value", Flag(step.value)},
                               {"unlogged_before", Text(unloggedText, unlogged)},
                               {"consequence", step.value ? "the podium's TEAM READY button becomes PAUSE"
                                                          : "the podium's button is TEAM READY again"}};
    host_.Log(LogRecord{LogLevel::kInfo, "pause allowed changed", fields});
  }

  void RunLabel(const Step& step) {
    using namespace effects_detail;
    const EffectResult result = surface_.SetLabel(step.text);
    if (result.status != EffectStatus::kDone) {
      LogNotDone(kStepLabel, step.reason, "none", result.status);
      return;
    }
    Number countText;
    const LogField fields[] = {{"text", step.text}, {"labels", Text(countText, result.count)}};
    host_.Log(LogRecord{LogLevel::kDebug, "pause label set", fields});
  }

  void RunRedraw(const Step& step) {
    surface_.RedrawPageTexts();
    const LogField fields[] = {{"reason", step.reason}};
    host_.Log(LogRecord{LogLevel::kDebug, "page texts redrawn", fields});
  }

  H& host_;
  Role role_;
  PauseSurface& surface_;
  State state_;
  bool rulesApplied_ = false;
  std::array<RecordBound, kBoundCount> bounds_{};
};

}  // namespace nevr_combat::match_control::pause_effects
