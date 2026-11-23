#pragma once

// The fake edge of the combat core's port (combat/combat_host.h): it records every call and lets a test deliver a message
// to the listener the core registered. It is the first edge built and the one every combat rule is proven on.

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "combat/combat_host.h"

namespace nevr_combat {

/// What Deliver answers: whether a registered listener took the message.
enum class DeliverResult { kDelivered, kNoHandler };

/// A message Send took.
struct SentMessage {
  std::uint64_t peer = 0;
  std::uint64_t type = 0;
  std::vector<std::uint8_t> body;
};

/// A record Log took, with its fields copied: the record's views point into the caller's frame.
struct LoggedRecord {
  LogLevel level = LogLevel::kInfo;
  std::string event;
  std::vector<std::pair<std::string, std::string>> fields;
};

// Every member is noexcept, as the port requires. The members that record (Send, Listen, Log) allocate; an allocation failure
// inside a noexcept member calls std::terminate. That is acceptable for a test fake: running out of memory in a unit test fails
// the run either way, and the fake throws nothing else, so no catch is needed.
class FakeHost {
 public:
  /// What the next Send answers. Anything but kOk records nothing, as the real send sends nothing.
  HostStatus sendStatus = HostStatus::kOk;
  /// What AuthorityPeer answers.
  PeerResult authority;
  /// What NowMs answers.
  std::uint64_t nowMs = 0;

  std::vector<SentMessage> sent;
  std::vector<LoggedRecord> logged;

  HostStatus Send(std::uint64_t peer, std::uint64_t type, Bytes body) noexcept {
    if (sendStatus != HostStatus::kOk) return sendStatus;
    sent.push_back(SentMessage{peer, type, std::vector<std::uint8_t>(body.begin(), body.end())});
    return HostStatus::kOk;
  }

  HostStatus Listen(std::uint64_t type, Handler handler, void* user) noexcept {
    if (type == 0 || handler == nullptr) return HostStatus::kBadArgument;
    if (listeners_.find(type) != listeners_.end()) return HostStatus::kDuplicateType;
    listeners_.emplace(type, Listener{handler, user});
    return HostStatus::kOk;
  }

  PeerResult AuthorityPeer() noexcept { return authority; }

  std::uint64_t NowMs() const noexcept { return nowMs; }

  void Log(const LogRecord& record) noexcept {
    LoggedRecord copy;
    copy.level = record.level;
    copy.event = std::string(record.event);
    for (const LogField& field : record.fields) copy.fields.emplace_back(std::string(field.key), std::string(field.value));
    logged.push_back(std::move(copy));
  }

  /// Delivers one message to the listener registered for `type`, as the game's broadcaster would.
  DeliverResult Deliver(std::uint64_t sender, std::uint64_t type, Bytes body) {
    const auto it = listeners_.find(type);
    if (it == listeners_.end()) return DeliverResult::kNoHandler;
    it->second.handler(it->second.user, sender, type, body);
    return DeliverResult::kDelivered;
  }

 private:
  struct Listener {
    Handler handler;
    void* user;
  };
  std::map<std::uint64_t, Listener> listeners_;
};

}  // namespace nevr_combat
