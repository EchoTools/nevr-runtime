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

#include "combat/combat_messages.h"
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

/// How many typed messages of a type one peer may send in a window (ADR 0050 section 7). A type registered without its own
/// rate (`perType` false) is counted by the host's per-peer typed bound, shared by every such type: the plugin types, as
/// they always were. A type with `perType` is counted per (peer, type) with `perWindow` in `windowMs`.
struct TypedRate {
  bool perType = false;
  std::uint32_t perWindow = 0;
  std::uint64_t windowMs = 0;
};

// ADR 0050 section 7: the combat core's bounds. Each is the most messages one peer may send of one type in kCombatWindowMs.
// The 10 is the host's own per-peer bound, applied per type; the medigun beam's 20 is 10 resends at one per 1000 ms plus 10
// edges; a link or unlink is 64 targets times 20 flips in 10 s (ConeTable, kLinkMinMs).
inline constexpr std::uint64_t kCombatWindowMs = 10000;
inline constexpr std::uint32_t kCombatTypePerWindow = 10;
inline constexpr std::uint32_t kMedigunBeamPerWindow = 20;
inline constexpr std::uint32_t kOverchargeLinkPerWindow = 1280;
inline constexpr std::uint32_t kOverchargeUnlinkPerWindow = 1280;
inline constexpr TypedRate kCombatTypeRate{true, kCombatTypePerWindow, kCombatWindowMs};
inline constexpr TypedRate kMedigunBeamRate{true, kMedigunBeamPerWindow, kCombatWindowMs};
inline constexpr TypedRate kOverchargeLinkRate{true, kOverchargeLinkPerWindow, kCombatWindowMs};
inline constexpr TypedRate kOverchargeUnlinkRate{true, kOverchargeUnlinkPerWindow, kCombatWindowMs};

/// The owner the combat core registers every handler under: the PC edge's plugin id (combat/combat_host_windows.h
/// kCombatPluginId, which this header does not include; plugin_broadcast_test.cpp ties the two).
inline constexpr std::string_view kCombatOwner = "combat";

/// One combat type and the bound it is counted by.
struct CombatTypeRate {
  std::uint64_t type = 0;
  TypedRate rate;
};

/// ADR 0050 section 7, the one table: each of the fifteen combat types (combat/combat_messages.h, ADR section 4) and its bound.
inline constexpr CombatTypeRate kCombatTypeRates[] = {
    {nevr_combat::kItemUseType, kCombatTypeRate},
    {nevr_combat::kVeilType, kCombatTypeRate},
    {nevr_combat::kPointType, kCombatTypeRate},
    {nevr_combat::kTeleportType, kCombatTypeRate},
    {nevr_combat::kOverchargeType, kCombatTypeRate},
    {nevr_combat::kDroneKilledType, kCombatTypeRate},
    {nevr_combat::kMedigunBeamType, kMedigunBeamRate},
    {nevr_combat::kMedigunStateType, kCombatTypeRate},
    {nevr_combat::kRulesAskType, kCombatTypeRate},
    {nevr_combat::kMapAskType, kCombatTypeRate},
    {nevr_combat::kRulesType, kCombatTypeRate},
    {nevr_combat::kMapSwitchType, kCombatTypeRate},
    {nevr_combat::kOverchargeUseType, kCombatTypeRate},
    {nevr_combat::kOverchargeLinkType, kOverchargeLinkRate},
    {nevr_combat::kOverchargeUnlinkType, kOverchargeUnlinkRate},
};

/// The rate a listen registers `type` with, chosen by the host from who listens (#2840): the combat owner's bound for one of the
/// fifteen combat types, else the shared per-peer bound. The plugin ABI's listen carries no rate, so no plugin gives its type one.
inline TypedRate ListenRate(std::string_view owner, std::uint64_t type) {
  if (owner != kCombatOwner) return TypedRate{};
  for (const CombatTypeRate& row : kCombatTypeRates) {
    if (row.type == type) return row.rate;
  }
  return TypedRate{};
}

class PeerDispatch {
 public:
  /// Registers `fn` for `type` on behalf of `owner`, with the rate its messages are bounded by (default: the shared per-peer
  /// bound). Checks in order: an empty owner, a zero type, a null handler, a reserved type, then a type that already has a
  /// handler (of any owner).
  RegisterResult Register(std::string_view owner, std::uint64_t type, HandlerFn fn, void* user, TypedRate rate = TypedRate{}) {
    if (owner.empty()) return RegisterResult::kEmptyOwner;
    if (type == 0) return RegisterResult::kZeroType;
    if (fn == nullptr) return RegisterResult::kNullHandler;
    if (type == kCapabilitiesType || type == kPingType || type == kPongType) return RegisterResult::kReservedType;
    std::lock_guard<std::mutex> lock(mutex_);
    if (handlers_.find(type) != handlers_.end()) return RegisterResult::kDuplicateType;
    handlers_.emplace(type, Entry{std::string(owner), fn, user, rate});
    return RegisterResult::kOk;
  }

  /// The rate `type`'s messages are bounded by: the one it was registered with, else the shared per-peer bound.
  TypedRate RateOf(std::uint64_t type) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = handlers_.find(type);
    return it == handlers_.end() ? TypedRate{} : it->second.rate;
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
    TypedRate rate;
  };

  mutable std::mutex mutex_;
  std::map<std::uint64_t, Entry> handlers_;
};

/// The rate decision for a typed message the platform half takes (ADR 0050 section 7). A type registered with its own rate
/// is counted per (sender, type) with that rate, and a client takes it from its authority without a count; every other type is
/// counted by the host's per-peer typed bound (AcceptLimiter), as the plugin types always were. A combat type is never counted
/// by the shared limiter, so a peer's plugin messages cannot drop its combat messages, and its combat messages cannot drop its
/// plugin messages.
class TypedLimits {
 public:
  /// True when the message is taken now; `*dropped` is then the count of messages of its counter dropped since its last taken
  /// one. `onServer` is the side this process runs on. The sender has already been admitted (Admit), so on a client it is the
  /// authority: the server is the authority, and a combat outcome a client drops is lost to the player.
  bool Take(const PeerDispatch& table, std::uint64_t sender, std::uint64_t type, bool onServer, std::uint64_t nowMs,
            std::uint64_t* dropped) {
    const TypedRate rate = table.RateOf(type);
    if (!rate.perType) return shared_.Take(sender, nowMs, dropped);
    if (!onServer) {
      *dropped = 0;
      return true;
    }
    return perType_.Take(sender, type, nowMs, rate.windowMs, rate.perWindow, dropped);
  }

 private:
  AcceptLimiter shared_;
  TypeAcceptLimiter perType_;
};

}  // namespace nevr_peer_message
