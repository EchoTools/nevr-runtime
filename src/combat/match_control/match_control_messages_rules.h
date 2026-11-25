#pragma once

// The decisions of the match-control messages' sender and listeners (docs/adr/0050-combat-message-schema.md sections 3, 4, 7 and 8):
// message #9 nevr_combat_rules_ask, which a client sends its server for a podium's PAUSE press, and message #11 nevr_combat_rules,
// which the server sends every peer of its match when its state changes. The codecs are match_control_asks_rules.h and
// match_control_announce_rules.h and the state is match_control_state.h; this header holds what lies between them and the edge:
//
//   - which of the two types a role takes (the wrong direction is `not_for_server` or `not_for_client`) and from whom (a server
//     from a peer of its match, a client from its authority peer, else `wrong_sender`), decided before the body is read;
//   - the podium's ask, read from the mailbox's two ask bytes (a PAUSE press is the only ask the release sends);
//   - the bounds of the records the core states (ADR section 8: at most 10 lines in 10 s, the rest counted);
//   - the rate each type registers with (ADR section 7).
//
// Pure: the standard library and the codecs above. It writes no log line, reads no game memory and holds no clock: a time is handed
// in. The component's core, match_control_messages.h, calls these from the edge's handlers.

#include <cstdint>
#include <optional>
#include <span>

#include "combat/match_control/match_control_announce_rules.h"
#include "combat/match_control/match_control_asks_rules.h"

namespace nevr_combat::match_control {

// ---- the role

enum class Role : std::uint8_t { kServer, kClient };

// ---- admission (ADR section 4: "the combat core refuses the wrong direction", after the host's own Admit)

enum class Admission : std::uint8_t {
  kTaken,
  kNotForServer,  // a `rules` message reached a server: it is the server's own announcement, which only a client takes
  kNotForClient,  // a `rules_ask` reached a client: it is a client's request, which only a server takes
  kWrongSender,   // a server's sender is not a peer of its match, or a client's is not its authority peer
};

inline const char* AdmissionName(Admission a) {
  switch (a) {
    case Admission::kTaken: return "taken";
    case Admission::kNotForServer: return "not_for_server";
    case Admission::kNotForClient: return "not_for_client";
    case Admission::kWrongSender: return "wrong_sender";
  }
  return "unknown";
}

/// A `rules_ask` (client to server) taken by `role` from `sender`. `serverPeers` are the peers of the server's match.
inline Admission AdmitRulesAsk(Role role, std::uint64_t sender, std::span<const std::uint64_t> serverPeers) {
  if (role == Role::kClient) return Admission::kNotForClient;
  for (const std::uint64_t peer : serverPeers) {
    if (peer == sender) return Admission::kTaken;
  }
  return Admission::kWrongSender;
}

/// A `rules` message (server to clients) taken by `role` from `sender`. `authority` is the client's authority peer, when it has one:
/// a client with none cannot say the message came from its server, so the message is `wrong_sender`.
inline Admission AdmitRules(Role role, std::uint64_t sender, std::optional<std::uint64_t> authority) {
  if (role == Role::kServer) return Admission::kNotForServer;
  return authority && *authority == sender ? Admission::kTaken : Admission::kWrongSender;
}

// ---- the podium's ask (veilnet.cpp Tick's client loop, read and not copied)

// The mailbox's ask byte (rules_state.h kClassicWant): the kind of ask in its high bits, the value in bit 0. The runtime's
// rules_state.h names kWantPause; the test ties the constants here to it (this header may not include the runtime's).
inline constexpr std::uint8_t kPodiumWantChassis = 0x80;
inline constexpr std::uint8_t kPodiumWantRate = 0x40;
inline constexpr std::uint8_t kPodiumWantPause = 0x20;
inline constexpr std::uint8_t kPodiumValueBit = 0x01;

/// The rules_ask a podium's ask byte means, when it is a PAUSE ask; nothing for any other ask. The kinds are told apart in the order
/// the podium's loop tells them (SERIES-10 ONLY, then POINT RATE, then PAUSE): a byte with a higher kind's bit set is that kind's
/// ask, whatever else it holds. The release sends only PAUSE (a PAUSE press is the one RULES-page ask it keeps), so every other ask
/// is nothing here and the caller does not send it.
inline std::optional<RulesAsk> PodiumPauseAsk(std::uint8_t want) {
  if ((want & (kPodiumWantChassis | kPodiumWantRate)) != 0) return std::nullopt;
  if ((want & kPodiumWantPause) == 0) return std::nullopt;
  RulesAsk ask;
  ask.rule = AskRule::kPause;
  ask.on = (want & kPodiumValueBit) != 0;
  return ask;
}

// ---- the rate each type registers with (ADR section 7)

/// How many messages of one type one peer may send in a window: the host's own per-peer bound, applied per type. The runtime's
/// TypedRate (src/runtime/compat/peer_dispatch_rules.h kCombatTypeRate) holds the same two numbers; the binding's test ties them.
struct ListenRate {
  std::uint32_t perWindow = 0;
  std::uint64_t windowMs = 0;
};
inline constexpr std::uint32_t kTypePerWindow = 10;
inline constexpr std::uint64_t kTypeWindowMs = 10000;
inline constexpr ListenRate kRulesAskRate{kTypePerWindow, kTypeWindowMs};
inline constexpr ListenRate kRulesRate{kTypePerWindow, kTypeWindowMs};

// ---- the records' bound (ADR section 8)

/// At most kRecordsPerWindow records of one kind in each kRecordWindowMs window; the records a window does not write are counted and
/// the next written record carries the count, so none goes uncounted. (The PC edge's own WindowLimiter is the same bound for its
/// lines; the core may not include the edge's header.)
inline constexpr std::uint32_t kRecordsPerWindow = 10;
inline constexpr std::uint64_t kRecordWindowMs = 10000;

class RecordBound {
 public:
  /// True when this record is written now; `*unlogged` is then the count of records not written since the last written one.
  bool Take(std::uint64_t nowMs, std::uint64_t* unlogged) {
    if (!started_ || nowMs - windowStartMs_ >= kRecordWindowMs) {
      started_ = true;
      windowStartMs_ = nowMs;
      written_ = 0;
    }
    if (written_ >= kRecordsPerWindow) {
      ++pending_;
      return false;
    }
    ++written_;
    *unlogged = pending_;
    pending_ = 0;
    return true;
  }

 private:
  bool started_ = false;
  std::uint64_t windowStartMs_ = 0;
  std::uint32_t written_ = 0;
  std::uint64_t pending_ = 0;
};

// ---- comparing two rules messages (a repeated message has no second effect, ADR section 3)

/// True when two `rules` messages hold the same nine fields. Their round times are compared as the bits of the floats the body
/// carries (a NaN never reaches here: the decoder refuses it).
inline bool SameRules(const RulesMessage& a, const RulesMessage& b) {
  return a.loadout == b.loadout && a.series10Only == b.series10Only && a.pause == b.pause && a.payloadMap == b.payloadMap &&
         a.drivingToCheckpoint == b.drivingToCheckpoint && a.pauseQueued == b.pauseQueued && a.pointRate == b.pointRate &&
         a.payloadSpeed == b.payloadSpeed && a.roundTotalS == b.roundTotalS;
}

}  // namespace nevr_combat::match_control
