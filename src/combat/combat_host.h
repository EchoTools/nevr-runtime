#pragma once

// The combat core's port: what an edge offers the combat core (docs/quest/combat/combat_host.md).
//
// The core is written against the concept CombatHost and calls an edge only through it: send a typed message, listen for
// a type, ask for the authority peer, read a millisecond clock, write a log record. An edge is a platform's binding of
// those five calls (the PC's, seam S07, to the game's broadcaster; the Quest's later) or the fake of
// combat/tests/combat_host_fake.h. This header names no platform, no game address and no other nEVR header, so the core
// builds for PC and Quest from the same files.
//
// Every call answers a value and none can throw: the concept requires each member to be noexcept, so an edge whose member
// can throw is refused at compile time. A status for the send, the listen and the authority peer, a void for the log. The statuses are the values of the plugin ABI's NevrBroadcastStatus
// (sdk/include/nevr/plugin_interface.h) so the PC edge converts by value; combat/tests/combat_host_test.cpp ties each pair.

#include <concepts>
#include <cstdint>
#include <span>
#include <string_view>

namespace nevr_combat {

/// What Send, Listen and AuthorityPeer answer. Each number is the one NevrBroadcastStatus gives the same word (the SDK
/// header is the one home of their meaning).
enum class HostStatus : std::int32_t {
  kOk = 0,             // done
  kNotReady = 1,       // the edge offers the call and has no session yet: try again on a later frame
  kBadArgument = 2,    // a zero type, a null handler, or a body the edge cannot send
  kReservedType = 3,   // the type is one the host keeps for its own messages
  kDuplicateType = 4,  // a handler already listens for the type: one handler per type
  kSendFailed = 5,     // the game refused the send
  kNotOffered = 6,     // the edge does not offer the call in this role: final, never retried
};

/// The bytes of a message body, read-only and not owned.
using Bytes = std::span<const std::uint8_t>;

/// What a listener is called with: `user` is the pointer it was registered with, `sender` the peer the message came from,
/// `type` the message's type and `body` its bytes, valid for the call only.
using Handler = void (*)(void* user, std::uint64_t sender, std::uint64_t type, Bytes body);

/// The answer of AuthorityPeer: the server's peer when `status` is kOk, else `peer` is 0 and means nothing.
struct PeerResult {
  HostStatus status = HostStatus::kNotReady;
  std::uint64_t peer = 0;
};

/// A record's level. The numbers are the game's CLog levels, as src/core/log_level.h names them, so an edge maps by value.
enum class LogLevel : std::uint32_t { kDebug = 1, kInfo = 2, kWarning = 4, kError = 8 };

/// One field of a record: a key and its value as text. The core passes the validated fields of a message, never its body.
struct LogField {
  std::string_view key;
  std::string_view value;
};

/// A record the core asks the edge to write. The edge adds the tag, the role and the run's header; the core states the event
/// (a word) and its fields (docs/standards/logging.md Rule 1).
struct LogRecord {
  LogLevel level = LogLevel::kInfo;
  std::string_view event;
  std::span<const LogField> fields;
};

/// The edge the combat core is written against.
template <class H>
concept CombatHost = requires(H& host, const H& constHost, std::uint64_t peer, std::uint64_t type, Bytes body, Handler handler,
                              void* user, const LogRecord& record) {
  /// Sends `body` as one message of `type` to `peer`, reliably. Nothing is sent unless the status is kOk.
  { host.Send(peer, type, body) } noexcept -> std::same_as<HostStatus>;
  /// Registers `handler` for the messages of `type`: one handler per type (kDuplicateType), never a null one (kBadArgument).
  { host.Listen(type, handler, user) } noexcept -> std::same_as<HostStatus>;
  /// The server's peer, for a client; a server answers kNotOffered.
  { host.AuthorityPeer() } noexcept -> std::same_as<PeerResult>;
  /// A millisecond clock; only differences of it mean anything.
  { constHost.NowMs() } noexcept -> std::same_as<std::uint64_t>;
  /// Writes `record`; the edge decides what reaches the log.
  { host.Log(record) } noexcept -> std::same_as<void>;
};

}  // namespace nevr_combat
