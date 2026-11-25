#pragma once

// The server's match-control state (docs/adr/0050-combat-message-schema.md sections 3, 4 and 5; messages #9, #10, #11 and #12).
// The rules a server holds for its match, the asks that change them, and the announcement each accepted change sends. Re-expressed
// from VeilNet's Handle and ResetRules (src/runtime/combat/veilnet.cpp, the RULES and PAUSE, LOADOUTS, SERIES-10 ONLY, POINT RATE
// and MAP SWITCH asks, and the new-session reset), read and not copied: the decisions are the same, the code is not.
//
// A client asks; this state decides (ADR 0050 section 3). Each ask is refused with a token when match control is off on this server
// (`match_control_off`), when the match is not a private match (`not_private`), or when a value is outside its bound
// (`out_of_range`, a state-side guard: a decoded ask already holds a bound value). An accepted ask that changes the state yields the
// announcement due: the `rules` body (message #11) for a rules ask, the `map_switch` body (message #12) for a map ask. An accepted
// ask that changes nothing yields none (veilnet.cpp relays 'G' only when the value moved). A map ask during a switch that is under way
// is accepted and has no effect: no announcement and no token, as in veilnet.cpp (`g_map_want`, `g_map_announce`, `g_map_leaving`).
//
// Platform-free: the standard library and the two codecs this header builds on (match_control_asks_rules.h, which carries the
// announce header too). It writes no log line (S16 logs the refusals and the changes) and holds no clock: the binding stores the
// end ResumeEndsAt gives when an ask leaves the state RESUMING, and calls ResumeEnded once ResumeDue says it is over. A session's
// generation is handed in (ObserveSession).
// The runtime's own header (src/runtime/combat/match_type.h) names a privacy the same way; this state's ClassifyGameType is the
// combat core's copy, which the binding will use once it is on this header (see the seam's note).

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include "combat/match_control/match_control_announce_rules.h"
#include "combat/match_control/match_control_asks_rules.h"

namespace nevr_combat::match_control {

// The rate every new session starts at (ADR 0050 section 5; src/runtime/combat/rules_state.h, kRateDefault: x1, 4 quarters).
inline constexpr std::uint32_t kRateDefault = 4;

// PAUSE's resume countdown (veilnet.cpp RESUME_MS, 5000 ms): from the ask that leaves the state RESUMING to the round going on.
// The state holds no clock. The binding stores ResumeEndsAt(now) when an ask leaves the state RESUMING, and calls ResumeEnded
// once ResumeDue(now, that end) holds (veilnet.cpp ApplyPause: `GetTickCount64() >= g_resume_at`).
inline constexpr std::uint64_t kResumeMs = 5000;
inline constexpr std::uint64_t ResumeEndsAt(std::uint64_t nowMs) { return nowMs + kResumeMs; }
inline constexpr bool ResumeDue(std::uint64_t nowMs, std::uint64_t endsAtMs) { return nowMs >= endsAtMs; }

// A match's privacy from its game type (veilnet.cpp's SessionPrivacy; the runtime's match_type.h names the same three values).
// The names differ from nevr_combat::MatchPrivacy on purpose: the runtime header of that name may be in the same translation unit.
enum class PrivacyState : std::uint8_t {
  kUnknown,  // no session yet in this process
  kPublic,
  kPrivate,
};

// A game type with "private" in its name is a private match (echo_arena_private, echo_combat_private, social_2.0_private); any other
// type is public; no session yet is unknown. The match is case sensitive, as the runtime's rule is.
inline PrivacyState ClassifyGameType(std::optional<std::string_view> gameType) {
  if (!gameType) return PrivacyState::kUnknown;
  return gameType->find("private") != std::string_view::npos ? PrivacyState::kPrivate : PrivacyState::kPublic;
}

// The refusal tokens this state decides (ADR 0050 section 3). The codec's own body tokens are refused before a state sees an ask.
enum class StateRefusal : std::uint8_t {
  kNone,
  kMatchControlOff,  // combat.match_control is off on this server: no ask is taken (veilnet.cpp: `if (!g_match_control) return`)
  kNotPrivate,       // the match is not a private match: the ask is refused (veilnet.cpp SessionPrivacy)
  kOutOfRange,       // a value outside its bound, which only a state-side caller can make (a decoded ask cannot)
};

inline const char* StateRefusalName(StateRefusal r) {
  switch (r) {
    case StateRefusal::kNone: return "none";
    case StateRefusal::kMatchControlOff: return "match_control_off";
    case StateRefusal::kNotPrivate: return "not_private";
    case StateRefusal::kOutOfRange: return "out_of_range";
  }
  return "none";
}

// What the match is, and what the server knows about its map and round, handed in with each ask. Every field is an input: the state
// reads no game memory. `pauseWaitsForCheckpoint` is the payload rule of veilnet.cpp (a pause on a payload map waits for the next
// checkpoint while the payload is not held), decided by the caller from the payload's facts.
struct AskContext {
  PrivacyState privacy = PrivacyState::kUnknown;
  bool payloadMap = false;
  bool pauseWaitsForCheckpoint = false;
  bool drivingToCheckpoint = false;
  float roundTotalS = 0.0f;  // seconds, finite, 0 to kRoundSecondsMax (the 'R' bound of ADR 0050 section 5)
};

// The result of one ask. `refusal` is kNone for an accepted ask. `changed` is true when the state moved. `ignored` is true for a
// map ask accepted while a switch is under way (no effect). Exactly one of `rules` and `mapSwitch` is set when an announcement is due.
struct AskOutcome {
  StateRefusal refusal = StateRefusal::kNone;
  bool changed = false;
  bool ignored = false;
  std::optional<RulesMessage> rules;
  std::optional<MapSwitchMessage> mapSwitch;
};

class MatchControlState {
 public:
  // `matchControlOn` is combat.match_control for this server.
  explicit MatchControlState(bool matchControlOn) : on_(matchControlOn) {}

  // VeilNet's once-per-session watch (NewSessionSeen, rules_state.h): `generation` is the session store's count. A generation seen
  // before is no new session; generation 0 (no session yet) changes nothing; the first session the process sees is not a new one.
  // Another generation resets the state and returns true. The reset is the one ResetRules makes (see Reset).
  bool ObserveSession(std::uint64_t generation) {
    if (generation == 0 || generation == seen_) return false;
    const bool again = seen_ != 0;
    seen_ = generation;
    if (again) Reset();
    return again;
  }

  // ResetRules: the rules back to the session defaults (LOADOUTS all, SERIES-10 ONLY off, POINT RATE and PAYLOAD SPEED x1, PAUSE off,
  // nothing queued). A map switch under way is not reset (veilnet.cpp's ResetRules does not touch g_map_want).
  void Reset() {
    loadout_ = Loadout::kAll;
    series10_ = false;
    pause_ = PauseState::kOff;
    pauseQueued_ = false;
    pointRate_ = kRateDefault;
    payloadSpeed_ = kRateDefault;
  }

  // A rules ask (message #9). The refusal, then the bound, then the state. A rate ask sets POINT RATE, or PAYLOAD SPEED on a payload map
  // (veilnet.cpp `g_payload_map ? g_pspeed : g_rate`).
  AskOutcome Ask(const RulesAsk& ask, const AskContext& ctx) {
    AskOutcome out = Gate(ctx.privacy);
    if (out.refusal != StateRefusal::kNone) return out;
    if (!RoundValid(ctx.roundTotalS)) return Refuse(StateRefusal::kOutOfRange);
    switch (ask.rule) {
      case AskRule::kLoadout:
        out.changed = loadout_ != ask.loadout;
        loadout_ = ask.loadout;
        break;
      case AskRule::kSeries10Only:
        out.changed = series10_ != ask.on;
        series10_ = ask.on;
        break;
      case AskRule::kRate: {
        if (ask.quarters < kMinRateQuarters || ask.quarters > kMaxRateQuarters) return Refuse(StateRefusal::kOutOfRange);
        std::uint32_t& rule = ctx.payloadMap ? payloadSpeed_ : pointRate_;
        out.changed = rule != ask.quarters;
        rule = ask.quarters;
        break;
      }
      case AskRule::kPause:
        out.changed = ApplyPause(ask.on, ctx.pauseWaitsForCheckpoint);
        break;
    }
    if (out.changed) out.rules = Snapshot(ctx);
    return out;
  }

  // A map ask (message #10). Accepted in a private match only; while a switch is under way it has no effect.
  AskOutcome Ask(const MapAsk& ask, const AskContext& ctx) {
    AskOutcome out = Gate(ctx.privacy);
    if (out.refusal != StateRefusal::kNone) return out;
    if (ask.map > kMaxMap) return Refuse(StateRefusal::kOutOfRange);
    if (mapSwitchUnderWay_) {
      out.ignored = true;
      return out;
    }
    mapSwitchUnderWay_ = true;
    out.changed = true;
    out.mapSwitch = MapSwitchMessage{.map = ask.map};
    return out;
  }

  // The binding calls this when the switch the accepted map ask started is done (every stage of veilnet.cpp's g_map_want,
  // g_map_announce and g_map_leaving is clear).
  void MapSwitchDone() { mapSwitchUnderWay_ = false; }

  // The `rules` body the state holds, with the round total and the map facts the caller holds (the announcement's nine fields).
  RulesMessage Snapshot(const AskContext& ctx) const {
    RulesMessage m;
    m.loadout = loadout_;
    m.series10Only = series10_;
    m.pause = pause_;
    m.payloadMap = ctx.payloadMap;
    m.drivingToCheckpoint = ctx.drivingToCheckpoint;
    m.pauseQueued = pauseQueued_;
    m.pointRate = pointRate_;
    m.payloadSpeed = payloadSpeed_;
    m.roundTotalS = ctx.roundTotalS;
    return m;
  }

  // The countdown is over: RESUMING goes to OFF and the round goes on (veilnet.cpp ApplyPause, `g_paused = PAUSE_OFF`). The rules body
  // is due when the state moved; from any other state nothing is due and nothing moves.
  std::optional<RulesMessage> ResumeEnded(const AskContext& ctx) {
    if (pause_ != PauseState::kResuming) return std::nullopt;
    pause_ = PauseState::kOff;
    return Snapshot(ctx);
  }

  // The payload rule's tick (veilnet.cpp ApplyPayload, its queued-pause lines). A queue is dropped when the match is not a payload map
  // or the pause is no longer off: Cat drops it with no relay, and this state announces the change (ADR 0050 section 7: a rules body on
  // each change of the state). A queue starts the pause at the first checkpoint the caller reports (`checkpointReached`: a checkpoint
  // since the queue was last asked; the binding keeps Cat's g_pause_queue_base and g_checkpoint_hits for it). A started pause clears
  // the queue. Returns the rules body when the queue or the pause moved.
  std::optional<RulesMessage> PayloadTick(const AskContext& ctx, bool checkpointReached) {
    bool moved = false;
    if (pauseQueued_ && (!ctx.payloadMap || pause_ != PauseState::kOff)) {
      pauseQueued_ = false;
      moved = true;
    }
    if (pauseQueued_ && checkpointReached) {
      pauseQueued_ = false;
      pause_ = PauseState::kOn;
      moved = true;
    }
    if (!moved) return std::nullopt;
    return Snapshot(ctx);
  }

  bool On() const { return on_; }
  Loadout GetLoadout() const { return loadout_; }
  bool Series10Only() const { return series10_; }
  PauseState Pause() const { return pause_; }
  bool PauseQueued() const { return pauseQueued_; }
  std::uint32_t PointRate() const { return pointRate_; }
  std::uint32_t PayloadSpeed() const { return payloadSpeed_; }
  bool MapSwitchUnderWay() const { return mapSwitchUnderWay_; }

 private:
  static bool RoundValid(float s) { return std::isfinite(s) && s >= 0.0f && s <= kRoundSecondsMax; }

  static AskOutcome Refuse(StateRefusal r) {
    AskOutcome out;
    out.refusal = r;
    return out;
  }

  // The server gate: match control on, then a private match (veilnet.cpp checks the first before anything, the second per ask).
  AskOutcome Gate(PrivacyState privacy) const {
    if (!on_) return Refuse(StateRefusal::kMatchControlOff);
    if (privacy != PrivacyState::kPrivate) return Refuse(StateRefusal::kNotPrivate);
    return AskOutcome{};
  }

  // PAUSE from running or resuming; UNPAUSE only from paused, into the resume countdown (veilnet.cpp `want`). On a payload map a pause
  // from running waits for a checkpoint: the queue is set once, and the pause does not start. Returns true when the state moved.
  bool ApplyPause(bool on, bool waitsForCheckpoint) {
    const PauseState now = pause_;
    PauseState want = on ? PauseState::kOn : now == PauseState::kOn ? PauseState::kResuming : now;
    bool changed = false;
    if (want == PauseState::kOn && now == PauseState::kOff && waitsForCheckpoint) {
      if (!pauseQueued_) {
        pauseQueued_ = true;
        changed = true;
      }
      want = now;
    }
    if (want != now) {
      pause_ = want;
      changed = true;
    }
    return changed;
  }

  bool on_;
  std::uint64_t seen_ = 0;
  Loadout loadout_ = Loadout::kAll;
  bool series10_ = false;
  PauseState pause_ = PauseState::kOff;
  bool pauseQueued_ = false;
  std::uint32_t pointRate_ = kRateDefault;
  std::uint32_t payloadSpeed_ = kRateDefault;
  bool mapSwitchUnderWay_ = false;
};

}  // namespace nevr_combat::match_control
