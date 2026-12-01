#pragma once

// The match-control messages' sender and listeners, written against the combat core's port (combat/combat_host.h): a client's podium
// PAUSE press goes to its server as message #9 nevr_combat_rules_ask, the server decides it with the state in match_control_state.h
// and sends message #11 nevr_combat_rules to every peer of its match when the state changes, and a client applies what it takes to
// the RULES mailbox (docs/adr/0050-combat-message-schema.md sections 3 to 5, 7 and 8; the records are in
// docs/quest/combat/match_control_messages.md).
//
// Re-expressed from VeilNet's PAUSE path (src/runtime/combat/veilnet.cpp: Tick's client loop, Handle's 'C' and 'G' branches,
// ApplyPause's countdown, ResetRules), read and not copied. The decisions are the headers this one calls; the core holds no decision of
// its own beyond the order in which it asks them.
//
// This is the core, not an edge: it names no platform and no game address, and it reads and writes the game only through the three
// seams below, which the PC binding (src/runtime/combat/bindings/match_control_messages.cpp) implements:
//   - ServerInputs, what only the server reads: the peers of its match, the match's privacy and the payload's facts, the session count;
//   - RulesSink, where a rules message lands: the RULES mailbox's bytes;
//   - the port's own five calls (send, listen, authority peer, clock, log).
//
// Inert: nothing in the runtime constructs a MatchControl until the cutover seam that removes VeilNet's PAUSE path does (brief 19
// step B2). Both roles register both types, so a message of the wrong direction is refused by name and not as an unknown type.
//
// Threads: every call is made on the game thread, as the port requires; the class holds no lock. A handler never throws: what it
// calls may allocate, and a std::exception that escapes is caught at the handler's boundary and written as one Warning.

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/match_control/match_control_messages_rules.h"
#include "combat/match_control/payload_facts.h"
#include "combat/match_control/match_control_state.h"

namespace nevr_combat::match_control {

/// What only the server reads, handed in so the core reads no game memory.
class ServerInputs {
 public:
  virtual ~ServerInputs() = default;
  /// The broadcaster peers of the server's match (the host's MatchView::peers). The view is valid until the next call.
  virtual std::span<const std::uint64_t> Peers() = 0;
  /// The match's privacy, the payload's facts and the round total as the server holds them now.
  virtual AskContext Context() = 0;
  /// The session store's count (nevr_arena_round_time::SessionGeneration): another count is a new session.
  virtual std::uint64_t SessionGeneration() = 0;
};

/// Where a rules message lands: the RULES mailbox. A server writes what its own state shows, a client what its server announced.
class RulesSink {
 public:
  virtual ~RulesSink() = default;
  /// The shown bytes of `rules` (PAUSE, PAUSE queued, LOADOUTS, SERIES-10 ONLY, POINT RATE, the payload's bytes).
  virtual void ApplyShown(const RulesMessage& rules) = 0;
  /// A client's copy of the server's round time T. A server's T is its own and is never written back.
  virtual void ApplyRoundTotal(float seconds) = 0;
  /// A server's new session: the mailbox back to the session defaults (VeilNet's ResetRules).
  virtual void NewSession() = 0;
};

namespace messages_detail {

inline constexpr std::string_view kKindRulesAsk = "rules_ask";
inline constexpr std::string_view kKindRules = "rules";
inline constexpr std::string_view kKindUnknown = "unknown";
inline constexpr std::size_t kNumberChars = 32;  // a 64-bit decimal, or the shortest text of a float, and room
using Number = std::array<char, kNumberChars>;

inline std::string_view Text(Number& buffer, std::uint64_t value) {
  const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  return std::string_view(buffer.data(), static_cast<std::size_t>(result.ptr - buffer.data()));
}

inline std::string_view Text(Number& buffer, float value) {
  const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  return std::string_view(buffer.data(), static_cast<std::size_t>(result.ptr - buffer.data()));
}

inline const char* Flag(bool value) { return value ? "true" : "false"; }

inline std::string_view KindOf(std::uint64_t type) {
  if (type == kRulesAskType) return kKindRulesAsk;
  if (type == kRulesType) return kKindRules;
  return kKindUnknown;
}

inline const char* StatusName(HostStatus status) {
  switch (status) {
    case HostStatus::kOk: return "ok";
    case HostStatus::kNotReady: return "not_ready";
    case HostStatus::kBadArgument: return "bad_argument";
    case HostStatus::kReservedType: return "reserved_type";
    case HostStatus::kDuplicateType: return "duplicate_type";
    case HostStatus::kSendFailed: return "send_failed";
    case HostStatus::kNotOffered: return "not_offered";
  }
  return "unknown";
}

/// The rule a rules_ask names, as its body spells it.
inline const char* AskRuleWord(AskRule rule) {
  switch (rule) {
    case AskRule::kLoadout: return ask_detail::kLoadoutRule;
    case AskRule::kSeries10Only: return ask_detail::kSeries10Rule;
    case AskRule::kRate: return ask_detail::kRateRule;
    case AskRule::kPause: return ask_detail::kPauseRule;
  }
  return "unknown";
}

/// The value a rules_ask asks for, as text: a flag is on or off, a loadout is its word, a rate is its quarters.
inline std::string_view AskValueText(const RulesAsk& ask, Number& buffer) {
  switch (ask.rule) {
    case AskRule::kLoadout: return detail::LoadoutWord(ask.loadout);
    case AskRule::kSeries10Only:
    case AskRule::kPause: return ask.on ? "on" : "off";
    case AskRule::kRate: return Text(buffer, static_cast<std::uint64_t>(ask.quarters));
  }
  return "unknown";
}

inline std::string_view BodyText(Bytes body) {
  return std::string_view(reinterpret_cast<const char*>(body.data()), body.size());
}

}  // namespace messages_detail

/// What PollPodium did with the podium's ask bytes.
enum class PodiumResult : std::uint8_t {
  kNothing,    // the request count has not moved
  kOff,        // not a client, or match control is off here: the podium is not asked
  kOtherAsk,   // the count moved and the ask is not PAUSE: consumed, nothing sent (the release sends PAUSE only)
  kNotReady,   // the server (or the broadcaster) is not there yet: not consumed, the next call asks again
  kNotSent,    // the ask could not be sent and will not be retried: consumed, one Warning written
  kAsked,      // one rules_ask sent
};

template <CombatHost H>
class MatchControl {
 public:
  /// `host` is the edge. `matchControlOn` is combat.match_control on this machine. `inputs` is the server's (null on a client);
  /// `sink` is the mailbox. `seenRequests` is the podium's request count (mailbox +0x12) when the loop starts: the first ask is the
  /// first change from it. All three pointers must outlive the object.
  MatchControl(H& host, Role role, bool matchControlOn, ServerInputs* inputs, RulesSink* sink, std::uint8_t seenRequests)
      : host_(host), role_(role), matchControlOn_(matchControlOn), inputs_(inputs), sink_(sink), state_(matchControlOn),
        seenRequests_(seenRequests) {}
  MatchControl(const MatchControl&) = delete;
  MatchControl& operator=(const MatchControl&) = delete;

  /// Listens for both types, on both roles. Every listen is asked (a listen the edge answers kNotReady for is kept and retried by
  /// the edge); the answer is the first status that is not kOk, or kOk.
  HostStatus Register() noexcept {
    const HostStatus asks = host_.Listen(kRulesAskType, &MatchControl::RulesAskThunk, this);
    const HostStatus rules = host_.Listen(kRulesType, &MatchControl::RulesThunk, this);
    return asks != HostStatus::kOk ? asks : rules;
  }

  /// A client's podium: `requests` and `want` are the mailbox's two ask bytes (+0x12, +0x13), read each frame. A PAUSE ask is one
  /// rules_ask to the authority peer; the count is taken as seen only when the ask was sent or can never be.
  PodiumResult PollPodium(std::uint8_t requests, std::uint8_t want) noexcept {
    PodiumResult result = PodiumResult::kNothing;
    Guarded(kRulesAskType, 0, 0, [&] { result = PollPodiumChecked(requests, want); });
    return result;
  }

  /// A server's once-per-frame work: a new session resets the rules, and the end of the resume countdown ends PAUSE. A client does
  /// nothing here.
  void Tick() noexcept {
    Guarded(kRulesType, 0, 0, [&] {
      if (role_ != Role::kServer || inputs_ == nullptr) return;
      CheckSession();
      if (!resumeEndsAtMs_ || !ResumeDue(host_.NowMs(), *resumeEndsAtMs_)) return;
      resumeEndsAtMs_.reset();
      const std::optional<RulesMessage> ended = state_.ResumeEnded(inputs_->Context());
      if (!ended) return;
      Apply(*ended);
      Announce(*ended, "resume_ended", inputs_->Peers());
    });
  }

  /// The server greets `peer` (the host's GreetBook, once per peer per session): it is sent the rules as they stand.
  void Greet(std::uint64_t peer) noexcept {
    Guarded(kRulesType, peer, 0, [&] {
      if (role_ != Role::kServer || inputs_ == nullptr) return;
      CheckSession();
      const std::array<std::uint64_t, 1> one{peer};
      Announce(state_.Snapshot(inputs_->Context()), "greet", one);
    });
  }

  const MatchControlState& State() const { return state_; }

 private:
  static constexpr std::string_view kRefusedConsequence = "the message is dropped and nothing acts on it";

  static void RulesAskThunk(void* self, std::uint64_t sender, std::uint64_t type, Bytes body) noexcept {
    MatchControl& core = *static_cast<MatchControl*>(self);
    core.Guarded(type, sender, body.size(), [&] { core.OnRulesAsk(sender, body); });
  }

  static void RulesThunk(void* self, std::uint64_t sender, std::uint64_t type, Bytes body) noexcept {
    MatchControl& core = *static_cast<MatchControl*>(self);
    core.Guarded(type, sender, body.size(), [&] { core.OnRules(sender, body); });
  }

  /// Runs `work`; a std::exception that escapes it (an allocation, or a seam that throws) is one Warning and the handler returns.
  template <class F>
  void Guarded(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, F&& work) noexcept {
    try {
      work();
    } catch (const std::exception&) {
      std::uint64_t suppressed = 0;
      if (!refusals_.Take(host_.NowMs(), &suppressed)) return;
      messages_detail::Number peerText;
      messages_detail::Number bytesText;
      messages_detail::Number suppressedText;
      const LogField fields[] = {{"kind", messages_detail::KindOf(type)},
                                 {"peer", messages_detail::Text(peerText, peer)},
                                 {"bytes", messages_detail::Text(bytesText, bytes)},
                                 {"suppressed", messages_detail::Text(suppressedText, suppressed)},
                                 {"consequence", "the call threw: nothing more was done for it, and the game goes on"}};
      host_.Log(LogRecord{LogLevel::kWarning, "message handling failed", fields});
    }
  }

  // ---- the server: a rules_ask

  std::span<const std::uint64_t> Peers() { return inputs_ != nullptr ? inputs_->Peers() : std::span<const std::uint64_t>(); }

  void OnRulesAsk(std::uint64_t sender, Bytes body) {
    const Admission admission = AdmitRulesAsk(role_, sender, Peers());
    if (admission != Admission::kTaken) return Refuse(kRulesAskType, sender, body.size(), AdmissionName(admission));
    const AskResult<RulesAsk> ask = DecodeRulesAsk(messages_detail::BodyText(body));
    if (!ask) return Refuse(kRulesAskType, sender, body.size(), AskRefusalName(ask.error()));
    CheckSession();
    const AskOutcome outcome = state_.Ask(*ask, inputs_->Context());
    if (outcome.refusal != StateRefusal::kNone) return Refuse(kRulesAskType, sender, body.size(), StateRefusalName(outcome.refusal));
    Report(kRulesAskType, outcome.changed ? LogLevel::kInfo : LogLevel::kDebug, outcome.changed ? "rules_ask taken" : "rules_ask unchanged",
           sender, body.size(), *ask, outcome.changed);
    if (!outcome.changed || !outcome.rules) return;
    TrackResume();
    Apply(*outcome.rules);
    Announce(*outcome.rules, "ask", Peers());
  }

  /// The resume countdown starts when an ask leaves the state RESUMING, and a state that is not RESUMING has none.
  void TrackResume() {
    if (state_.Pause() != PauseState::kResuming) {
      resumeEndsAtMs_.reset();
    } else if (!resumeEndsAtMs_) {
      resumeEndsAtMs_ = ResumeEndsAt(host_.NowMs());
    }
  }

  /// A new session (another session count) puts the rules back to the defaults and tells every peer.
  void CheckSession() {
    if (inputs_ == nullptr || !state_.ObserveSession(inputs_->SessionGeneration())) return;
    resumeEndsAtMs_.reset();
    if (sink_ != nullptr) sink_->NewSession();
    const RulesMessage reset = state_.Snapshot(inputs_->Context());
    Apply(reset);
    Announce(reset, "session_reset", inputs_->Peers());
  }

  void Apply(const RulesMessage& rules) {
    if (sink_ != nullptr) sink_->ApplyShown(rules);
  }

  /// Sends `rules` to each of `peers`. One record: Info when every send went, Warning (with the first status) when one did not.
  void Announce(const RulesMessage& rules, std::string_view reason, std::span<const std::uint64_t> peers) {
    const std::string body = EncodeRules(rules);
    if (body.empty()) return;  // an out-of-range message: the encoder sends nothing it would refuse
    const Bytes bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
    std::size_t sent = 0;
    std::size_t failed = 0;
    HostStatus firstFailure = HostStatus::kOk;
    for (const std::uint64_t peer : peers) {
      const HostStatus status = host_.Send(peer, kRulesType, bytes);
      if (status == HostStatus::kOk) {
        ++sent;
      } else {
        if (failed == 0) firstFailure = status;
        ++failed;
      }
    }
    using namespace messages_detail;
    std::uint64_t unlogged = 0;
    const bool whole = failed == 0;
    if (!(whole ? rulesBound_ : refusals_).Take(host_.NowMs(), &unlogged)) return;
    Number peersText, sentText, failedText, bytesText, unloggedText;
    const LogField fields[] = {{"kind", kKindRules},
                               {"reason", reason},
                               {"peers", Text(peersText, static_cast<std::uint64_t>(peers.size()))},
                               {"sent", Text(sentText, static_cast<std::uint64_t>(sent))},
                               {"failed", Text(failedText, static_cast<std::uint64_t>(failed))},
                               {"bytes", Text(bytesText, static_cast<std::uint64_t>(body.size()))},
                               {"pause", detail::PauseWord(rules.pause)},
                               {"pause_queued", Flag(rules.pauseQueued)},
                               {whole ? "unlogged_before" : "status", whole ? Text(unloggedText, unlogged) : StatusName(firstFailure)},
                               {"consequence", whole ? "every peer of the match was told the rules"
                                                     : "a peer that was not sent them keeps the rules it last had until the next change"}};
    host_.Log(LogRecord{whole ? LogLevel::kInfo : LogLevel::kWarning, "rules announced", fields});
  }

  // ---- the client: the podium's ask

  PodiumResult PollPodiumChecked(std::uint8_t requests, std::uint8_t want) {
    if (role_ != Role::kClient || !matchControlOn_) return PodiumResult::kOff;
    if (requests == seenRequests_) return PodiumResult::kNothing;
    const std::optional<RulesAsk> ask = PodiumPauseAsk(want);
    if (!ask) {
      seenRequests_ = requests;
      return PodiumResult::kOtherAsk;
    }
    const PeerResult authority = host_.AuthorityPeer();
    if (authority.status == HostStatus::kNotReady) return PodiumResult::kNotReady;
    if (authority.status != HostStatus::kOk) return NotSent(requests, 0, authority.status, "no_authority");
    const AskResult<std::string> body = EncodeRulesAsk(*ask);
    if (!body) return NotSent(requests, authority.peer, HostStatus::kBadArgument, "not_encoded");
    const Bytes bytes(reinterpret_cast<const std::uint8_t*>(body->data()), body->size());
    const HostStatus status = host_.Send(authority.peer, kRulesAskType, bytes);
    if (status == HostStatus::kNotReady) return PodiumResult::kNotReady;
    if (status != HostStatus::kOk) return NotSent(requests, authority.peer, status, "send_refused");
    seenRequests_ = requests;
    Report(kRulesAskType, LogLevel::kInfo, "rules_ask asked", authority.peer, body->size(), *ask, true);
    return PodiumResult::kAsked;
  }

  PodiumResult NotSent(std::uint8_t requests, std::uint64_t peer, HostStatus status, std::string_view reason) {
    seenRequests_ = requests;
    using namespace messages_detail;
    std::uint64_t suppressed = 0;
    if (!refusals_.Take(host_.NowMs(), &suppressed)) return PodiumResult::kNotSent;
    Number peerText, suppressedText;
    const LogField fields[] = {{"kind", kKindRulesAsk},
                               {"peer", Text(peerText, peer)},
                               {"reason", reason},
                               {"status", StatusName(status)},
                               {"suppressed", Text(suppressedText, suppressed)},
                               {"consequence", "the PAUSE press was not sent: the server never hears it, and the podium shows the old state"}};
    host_.Log(LogRecord{LogLevel::kWarning, "rules_ask not sent", fields});
    return PodiumResult::kNotSent;
  }

  // ---- the client: a rules message

  void OnRules(std::uint64_t sender, Bytes body) {
    std::optional<std::uint64_t> authorityPeer;
    if (role_ == Role::kClient) {
      const PeerResult authority = host_.AuthorityPeer();
      if (authority.status == HostStatus::kOk) authorityPeer = authority.peer;
    }
    const Admission admission = AdmitRules(role_, sender, authorityPeer);
    if (admission != Admission::kTaken) return Refuse(kRulesType, sender, body.size(), AdmissionName(admission));
    const Decoded<RulesMessage> decoded = DecodeRules(messages_detail::BodyText(body));
    if (!decoded.Ok()) return Refuse(kRulesType, sender, body.size(), RefusalName(decoded.refusal));
    const RulesMessage& rules = decoded.value;
    const bool repeated = last_ && SameRules(*last_, rules);
    last_ = rules;
    if (sink_ != nullptr) {
      sink_->ApplyShown(rules);
      sink_->ApplyRoundTotal(rules.roundTotalS);
    }
    using namespace messages_detail;
    std::uint64_t unlogged = 0;
    if (!repeated && !rulesBound_.Take(host_.NowMs(), &unlogged)) return;
    Number peerText, bytesText, unloggedText, roundText;
    const LogField fields[] = {{"kind", kKindRules},
                               {"peer", Text(peerText, sender)},
                               {"bytes", Text(bytesText, static_cast<std::uint64_t>(body.size()))},
                               {"pause", detail::PauseWord(rules.pause)},
                               {"pause_queued", Flag(rules.pauseQueued)},
                               {"round_total_s", Text(roundText, rules.roundTotalS)},
                               {"unlogged_before", Text(unloggedText, unlogged)}};
    host_.Log(LogRecord{repeated ? LogLevel::kDebug : LogLevel::kInfo, repeated ? "rules repeated" : "rules applied", fields});
  }

  // ---- the records

  /// One Warning `message refused`, at most kRecordsPerWindow in a window, the rest counted in the next one's `suppressed`.
  void Refuse(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) {
    using namespace messages_detail;
    std::uint64_t suppressed = 0;
    if (!refusals_.Take(host_.NowMs(), &suppressed)) return;
    Number peerText, bytesText, suppressedText;
    const LogField fields[] = {{"kind", KindOf(type)},
                               {"peer", Text(peerText, peer)},
                               {"bytes", Text(bytesText, bytes)},
                               {"reason", reason},
                               {"suppressed", Text(suppressedText, suppressed)},
                               {"consequence", kRefusedConsequence}};
    host_.Log(LogRecord{LogLevel::kWarning, "message refused", fields});
  }

  /// The server's `rules_ask taken` (Info; Debug `rules_ask unchanged` when the ask moved nothing) and the client's `rules_ask asked`:
  /// the ask's validated fields, never its body.
  void Report(std::uint64_t type, LogLevel level, std::string_view event, std::uint64_t peer, std::uint64_t bytes, const RulesAsk& ask,
              bool changed) {
    using namespace messages_detail;
    std::uint64_t unlogged = 0;
    if (level != LogLevel::kDebug && !askBound_.Take(host_.NowMs(), &unlogged)) return;
    Number peerText, bytesText, valueText, unloggedText;
    const LogField fields[] = {{"kind", KindOf(type)},
                               {"peer", Text(peerText, peer)},
                               {"bytes", Text(bytesText, bytes)},
                               {"rule", AskRuleWord(ask.rule)},
                               {"value", AskValueText(ask, valueText)},
                               {"changed", Flag(changed)},
                               {"unlogged_before", Text(unloggedText, unlogged)}};
    host_.Log(LogRecord{level, event, fields});
  }

  H& host_;
  Role role_;
  bool matchControlOn_;
  ServerInputs* inputs_;
  RulesSink* sink_;
  MatchControlState state_;
  std::uint8_t seenRequests_;
  std::optional<std::uint64_t> resumeEndsAtMs_;
  std::optional<RulesMessage> last_;
  RecordBound askBound_;
  RecordBound rulesBound_;
  RecordBound refusals_;
};

}  // namespace nevr_combat::match_control
