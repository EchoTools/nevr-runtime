// peer_dispatch_rules.h: the table of plugin handlers for typed control messages on the game's broadcaster (brief 10 G1a,
// #2365 and the plugin message channel).
//
// A plugin registers one handler per message type, the CSymbol64 of the type's name. The platform half (G1c) takes a typed
// message with DecodeTyped (peer_message_rules.h), checks the sender with Admit(role, Kind::kNone, sender, authority,
// matchPeers) as it checks every message, and only then calls Deliver. This header owns the table and nothing else: no
// game, no platform, no logging. A log line for a registration or a refusal is the platform half's; it names the result
// with RegisterResultName.
//
// The host's own types (capabilities, ping, pong) are reserved: no plugin takes them.
//
// The table has no capacity constant. It holds the handlers of the plugins the config names, and a bound on that would
// need a game-record source (AGENTS.md "Limit source").
//
// A handler is a C function pointer from another DLL. Nothing here catches an exception; the platform half's boundary does.
// Deliver calls a handler with the table's lock released, so a handler may Register or RemoveOwner without deadlock.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include "runtime/compat/peer_message_rules.h"

namespace nevr_peer_message {

using HandlerFn = void (*)(void* user, std::uint64_t senderPeer, std::uint64_t type, const void* body, std::uint64_t size);

enum class RegisterResult { kOk, kEmptyOwner, kZeroType, kNullHandler, kReservedType, kDuplicateType };

/// The token a log line carries for a registration result (Rule 1: the reason as a word).
inline const char* RegisterResultName(RegisterResult r) {
  switch (r) {
    case RegisterResult::kOk: return "ok";
    case RegisterResult::kEmptyOwner: return "empty_owner";
    case RegisterResult::kZeroType: return "zero_type";
    case RegisterResult::kNullHandler: return "null_handler";
    case RegisterResult::kReservedType: return "reserved_type";
    case RegisterResult::kDuplicateType: return "duplicate_type";
  }
  return "unknown";
}

enum class DeliverResult { kDelivered, kNoHandler };

class PeerDispatch {
 public:
  /// Registers `fn` for `type` on behalf of `owner`. Checks in order: an empty owner, a zero type, a null handler, a reserved
  /// type, then a type that already has a handler (of any owner).
  RegisterResult Register(std::string_view owner, std::uint64_t type, HandlerFn fn, void* user) {
    if (owner.empty()) return RegisterResult::kEmptyOwner;
    if (type == 0) return RegisterResult::kZeroType;
    if (fn == nullptr) return RegisterResult::kNullHandler;
    if (type == kCapabilitiesType || type == kPingType || type == kPongType) return RegisterResult::kReservedType;
    std::lock_guard<std::mutex> lock(mutex_);
    if (handlers_.find(type) != handlers_.end()) return RegisterResult::kDuplicateType;
    handlers_.emplace(type, Entry{std::string(owner), fn, user});
    return RegisterResult::kOk;
  }

  /// Removes every handler `owner` registered. Returns how many were removed.
  std::size_t RemoveOwner(std::string_view owner) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t removed = 0;
    for (auto it = handlers_.begin(); it != handlers_.end();) {
      if (std::string_view(it->second.owner) == owner) {
        it = handlers_.erase(it);
        ++removed;
      } else {
        ++it;
      }
    }
    return removed;
  }

  bool Has(std::uint64_t type) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return handlers_.find(type) != handlers_.end();
  }

  /// The owner of `type`'s handler; empty when none is registered.
  std::string OwnerOf(std::uint64_t type) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = handlers_.find(type);
    return it == handlers_.end() ? std::string() : it->second.owner;
  }

  /// Calls the handler registered for `type` with the sender and the body bytes. The handler is copied under the lock and
  /// called after it is released.
  DeliverResult Deliver(std::uint64_t type, std::uint64_t senderPeer, const void* body, std::uint64_t size) {
    Entry entry{};
    {
      std::lock_guard<std::mutex> lock(mutex_);
      const auto it = handlers_.find(type);
      if (it == handlers_.end()) return DeliverResult::kNoHandler;
      entry = it->second;
    }
    entry.fn(entry.user, senderPeer, type, body, size);
    return DeliverResult::kDelivered;
  }

 private:
  struct Entry {
    std::string owner;
    HandlerFn fn = nullptr;
    void* user = nullptr;
  };

  mutable std::mutex mutex_;
  std::map<std::uint64_t, Entry> handlers_;
};

}  // namespace nevr_peer_message
