#pragma once

// The item-use relay's core: what a machine does with the five item-use messages of docs/adr/0050-combat-message-schema.md section 4
// (rows 1 to 5), written against the combat core's port (combat/combat_host.h) and against the game's cells (the concept ItemGame
// below). The decisions are item_use_rules.h's; this header holds the part that is not a pure rule: it registers the listeners,
// reads the codec's refusals and the rule's verdicts into log records, sends, and calls the game's cells.
//
// What each role does (the rules header says why):
//   - A server takes an item_use request from a peer of its match, adds a token to its own block when the item gives one, and
//     answers one outcome (veil, point, teleport or overcharge, by the request's item) to every other peer of the match.
//   - A client sees its own use of the veil and the point as a call of OnLocalUse (the game's cooldown node, rules header "where a client's
//     own use is seen") and of the teleport as a move of its counter (UseWatcher); for each it adds its local token and sends the server an
//     item_use request once its server states EchoCombat; it takes an outcome only from its authority peer and adds one token to the item's block for each id it has not seen.
//   - Every role registers all five types, so the combat core is the one owner of each (a plugin cannot take one), and a message of the
//     wrong direction reaches the core and is refused by name: not_for_server for an outcome on a server, not_for_client for a request
//     on a client (ADR section 4).
//
// The records it asks the edge to write (docs/quest/combat/item_use.md lists them; the edge adds `[NEVR.COMBAT]` and `role`). Each
// carries `kind`, `peer` and `bytes` where it answers a message, and never the body (docs/standards/logging.md Rule 4). The edge writes
// the `<kind> sent` and `<kind> received` lines itself.
//
// On PC the binding (src/runtime/combat/bindings/item_use_relay.cpp) includes this header, and the runtime's item_use_cutover
// (src/runtime/combat/combat.cpp) calls Install and OnFrame. It includes no platform and no runtime header, so the same file builds for
// the Quest.
//
// Threads: every call is made on the game thread, as the port requires; the class holds no lock.
// Lifetime: the host keeps the address of the relay as each listener's user pointer, so a relay outlives its listeners and is neither
// copied nor moved.

#include <array>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "combat/combat_host.h"
#include "combat/item_use/item_use_rules.h"

namespace nevr_combat::item_use {

/// What the relay needs of the game beyond the port: the use counters (the teleport's is the one it watches), the token blocks it writes, the one fact the
/// client waits for, the match the server answers to, and the process id the request ids mix in.
template <class G>
concept ItemGame = requires(G& game, const G& constGame, Item item) {
  /// The value of the item's use counter (the EC page's cells, ec_rules.h UseOf).
  { constGame.UseCounter(item) } noexcept -> std::same_as<std::uint32_t>;
  /// Adds one token to the item's block on this machine (ec_rules.h AddToken, with this machine's clock).
  { game.AddToken(item) } noexcept -> std::same_as<void>;
  /// Whether the server this client is connected to states EchoCombat (nevr_server_features, gate::SendAllowed's `answered`).
  { constGame.ServerStatesEchoCombat() } noexcept -> std::same_as<bool>;
  /// The peers of the server's match (the host's MatchView::peers). A client has none.
  { constGame.MatchPeers() } -> std::same_as<std::vector<std::uint64_t>>;
  /// This process's id, one input of a request id.
  { constGame.ProcessId() } noexcept -> std::same_as<std::uint32_t>;
};

/// How many lines of one kind the relay writes in one window: the edge's own bound for its refusals (combat_host_windows.h
/// kLogLinesPerWindow and kLogWindowMs; the test ties them), the rest counted in the next line's `suppressed`.
inline constexpr std::uint32_t kLogLinesPerWindow = 10;
inline constexpr std::uint64_t kLogWindowMs = 10000;

/// The word a HostStatus has in a log line (the edge's own names, combat_host_windows.cpp StatusName).
inline const char* StatusToken(HostStatus status) {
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

/// The types the relay registers: item_use and the four outcomes (ADR 0050 section 4, rows 1 to 5).
inline constexpr std::size_t kInstalledTypeCount = 5;

namespace detail {

/// The longest decimal text of a 64-bit unsigned value: its digits10 (19) plus the one digit digits10 does not count (20).
inline constexpr std::size_t kDecimalBytes = std::numeric_limits<std::uint64_t>::digits10 + 1;

/// At most kLogLinesPerWindow lines in each kLogWindowMs window; the lines a window does not write are counted and the next written line
/// carries the count.
class LineBound {
 public:
  bool Take(std::uint64_t nowMs, std::uint64_t* suppressed) {
    if (!started_ || nowMs - windowStartMs_ >= kLogWindowMs) {
      started_ = true;
      windowStartMs_ = nowMs;
      written_ = 0;
    }
    if (written_ >= kLogLinesPerWindow) {
      ++pending_;
      return false;
    }
    ++written_;
    *suppressed = pending_;
    pending_ = 0;
    return true;
  }

 private:
  bool started_ = false;
  std::uint64_t windowStartMs_ = 0;
  std::uint32_t written_ = 0;
  std::uint64_t pending_ = 0;
};

/// A number as text in a buffer the caller owns.
class Number {
 public:
  explicit Number(std::uint64_t value) {
    const std::to_chars_result r = std::to_chars(buf_.data(), buf_.data() + buf_.size(), value);
    len_ = static_cast<std::size_t>(r.ptr - buf_.data());
  }
  std::string_view View() const { return std::string_view(buf_.data(), len_); }

 private:
  std::array<char, kDecimalBytes> buf_{};
  std::size_t len_ = 0;
};

inline std::string_view TextOf(Bytes body) {
  return std::string_view(reinterpret_cast<const char*>(body.data()), body.size());
}

inline Bytes BytesOf(const std::string& text) {
  return Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

}  // namespace detail

template <CombatHost H, ItemGame G>
class ItemUseRelay {
 public:
  ItemUseRelay(H& host, G& game, Role role) : host_(host), game_(game), role_(role), watcher_(ReadCounters(game)) {}
  ItemUseRelay(const ItemUseRelay&) = delete;
  ItemUseRelay& operator=(const ItemUseRelay&) = delete;

  /// Registers the five types. A listen the edge answers kNotReady for is registered pending and the edge asks again, so it counts as
  /// done here; the first status that is neither kOk nor kNotReady is answered (the edge has written its own Warning for it), and
  /// the others are still registered. Writes one Info record with the counts.
  HostStatus Install() noexcept {
    HostStatus worst = HostStatus::kOk;
    std::uint64_t bound = 0;
    std::uint64_t pending = 0;
    std::uint64_t failed = 0;
    for (const std::uint64_t type : kListenedTypes) {
      const HostStatus status = host_.Listen(type, &ItemUseRelay::OnMessage, this);
      if (status == HostStatus::kOk) {
        ++bound;
      } else if (status == HostStatus::kNotReady) {
        ++pending;
      } else {
        ++failed;
        if (worst == HostStatus::kOk) worst = status;
      }
    }
    const detail::Number boundText(bound);
    const detail::Number pendingText(pending);
    const detail::Number failedText(failed);
    const detail::Number typesText(kInstalledTypeCount);
    const LogField fields[] = {{"types", typesText.View()}, {"bound", boundText.View()}, {"pending", pendingText.View()}, {"failed", failedText.View()}};
    Write(LogLevel::kInfo, "item_use relay installed", fields);
    return worst;
  }

  /// A client's own use of the veil or the point, seen in the game's cooldown node: one local token and one request to the server, with an
  /// id drawn from this client's tick, process, a count of its local uses and the item. False, and nothing done, on a server and for an
  /// item whose use is not taken from the node (UseFromNode).
  bool OnLocalUse(Item item) noexcept {
    if (role_ != Role::kClient || !UseFromNode(item)) return false;
    try {
      ++localUses_;
      const Use use{item, DrawRequestId(static_cast<std::uint32_t>(host_.NowMs()), game_.ProcessId(), localUses_, item)};
      if (LocalUseGivesToken(use.item)) game_.AddToken(use.item);
      SendUse(use);
      return true;
    } catch (const std::exception&) {
      Failed("on_local_use");
      return false;
    }
  }

  /// Once per frame. A client reads the teleport counter: each use is one request to the server (the teleport holds no local token). A
  /// server does nothing.
  void OnFrame() noexcept {
    if (role_ != Role::kClient) return;
    try {
      const UsePass pass = watcher_.Observe(ReadCounters(game_), static_cast<std::uint32_t>(host_.NowMs()), game_.ProcessId());
      for (std::size_t i = 0; i < pass.count; ++i) {
        const Use& use = pass.uses[i];
        if (LocalUseGivesToken(use.item)) game_.AddToken(use.item);
        SendUse(use);
      }
    } catch (const std::exception&) {
      Failed("on_frame");
    }
  }

 private:
  static constexpr std::array<std::uint64_t, kInstalledTypeCount> kListenedTypes{kItemUseMessageType, kVeilType, kPointType, kTeleportType, kOverchargeType};

  static UseCounters ReadCounters(const G& game) noexcept {
    UseCounters counters{};
    for (const Item item : kItems) {
      if (UseFromCounter(item)) counters[static_cast<std::size_t>(item)] = game.UseCounter(item);
    }
    return counters;
  }

  static void OnMessage(void* user, std::uint64_t sender, std::uint64_t type, Bytes body) {
    ItemUseRelay* const self = static_cast<ItemUseRelay*>(user);
    try {
      self->Receive(sender, type, body);
    } catch (const std::exception&) {
      self->Failed("on_message");
    }
  }

  // ---- receiving

  void Receive(std::uint64_t sender, std::uint64_t type, Bytes body) {
    const RuleRefusal direction = DirectionRefusal(role_, type);
    if (direction != RuleRefusal::kNone) {
      Refuse(type, sender, body.size(), RuleRefusalName(direction));
      return;
    }
    if (type == kItemUseMessageType) {
      ReceiveUse(sender, body);
    } else {
      ReceiveOutcome(sender, type, body);
    }
  }

  // The server's half: a request from a client.
  void ReceiveUse(std::uint64_t sender, Bytes body) {
    const Parsed<ItemUse> parsed = DecodeItemUse(detail::TextOf(body));
    if (parsed.refusal != Refusal::kNone) {
      Refuse(kItemUseMessageType, sender, body.size(), RefusalName(parsed.refusal));
      return;
    }
    const std::vector<std::uint64_t> peers = game_.MatchPeers();
    const UseDecision decision = server_.Decide(sender, peers, parsed.value);
    if (decision.verdict == Verdict::kRefused) {
      Refuse(kItemUseMessageType, sender, body.size(), RuleRefusalName(decision.refusal));
      return;
    }
    if (decision.verdict == Verdict::kDuplicate) {
      Repeated(kItemUseMessageType, sender, body.size(), decision.id);
      return;
    }
    if (decision.serverToken) game_.AddToken(decision.item);
    const std::string outBody = EncodeItemOutcome(ItemOutcome{decision.id});
    for (const std::uint64_t peer : decision.recipients) {
      const HostStatus status = host_.Send(peer, decision.outcomeType, detail::BytesOf(outBody));
      if (status != HostStatus::kOk) NotSent(decision.outcomeType, peer, decision.id, StatusToken(status));
    }
    const detail::Number id(decision.id);
    const detail::Number from(sender);
    const detail::Number recipients(decision.recipients.size());
    const LogField fields[] = {{"kind", KindOf(kItemUseMessageType)}, {"item", ItemWord(decision.item)}, {"id", id.View()},
                               {"peer", from.View()},                 {"recipients", recipients.View()},
                               {"server_token", decision.serverToken ? "true" : "false"},
                               {"consequence", "each recipient peer was sent the outcome (a failed send is reported by the message not sent record); "
                                               "the server adds its own token when server_token is true"}};
    Write(LogLevel::kInfo, "item_use taken", fields);
  }

  // The client's half: the server's outcome for another player's use.
  void ReceiveOutcome(std::uint64_t sender, std::uint64_t type, Bytes body) {
    const Parsed<ItemOutcome> parsed = DecodeItemOutcome(detail::TextOf(body));
    if (parsed.refusal != Refusal::kNone) {
      Refuse(type, sender, body.size(), RefusalName(parsed.refusal));
      return;
    }
    const PeerResult authority = host_.AuthorityPeer();
    const std::optional<std::uint64_t> authorityPeer =
        authority.status == HostStatus::kOk ? std::optional<std::uint64_t>(authority.peer) : std::nullopt;
    const OutcomeDecision decision = client_.Decide(sender, authorityPeer, type, parsed.value, host_.NowMs());
    if (decision.verdict == Verdict::kRefused) {
      Refuse(type, sender, body.size(), RuleRefusalName(decision.refusal));
      return;
    }
    if (decision.verdict == Verdict::kDuplicate) {
      Repeated(type, sender, body.size(), decision.id);
      return;
    }
    game_.AddToken(decision.item);
    const detail::Number id(decision.id);
    const detail::Number from(sender);
    const LogField fields[] = {{"kind", KindOf(type)}, {"id", id.View()}, {"peer", from.View()}};
    Write(LogLevel::kDebug, "token added", fields);
  }

  // ---- sending

  // One use of this client's own player: the request to the server, when the server has said it runs EchoCombat and the authority peer
  // is known. The local token was added before this (a use shows its effect here whatever the server hears of it).
  void SendUse(const Use& use) {
    if (!game_.ServerStatesEchoCombat()) {
      NotSent(kItemUseMessageType, 0, use.id, "server_states_no_echocombat");
      return;
    }
    const PeerResult authority = host_.AuthorityPeer();
    if (authority.status != HostStatus::kOk) {
      NotSent(kItemUseMessageType, 0, use.id, "no_authority");
      return;
    }
    const std::string body = EncodeItemUse(ItemUse{use.item, use.id});
    const HostStatus status = host_.Send(authority.peer, kItemUseMessageType, detail::BytesOf(body));
    if (status != HostStatus::kOk) NotSent(kItemUseMessageType, authority.peer, use.id, StatusToken(status));
  }

  // ---- records

  void Refuse(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, const char* reason) {
    std::uint64_t suppressed = 0;
    if (!refusedBound_.Take(host_.NowMs(), &suppressed)) return;
    const detail::Number from(peer);
    const detail::Number size(bytes);
    const detail::Number count(suppressed);
    const LogField fields[] = {{"kind", KindOf(type)}, {"peer", from.View()}, {"bytes", size.View()},
                               {"reason", reason},     {"suppressed", count.View()}};
    Write(LogLevel::kWarning, "message refused", fields);
  }

  void Repeated(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, std::uint32_t id) {
    const detail::Number from(peer);
    const detail::Number size(bytes);
    const detail::Number idText(id);
    const LogField fields[] = {{"kind", KindOf(type)}, {"peer", from.View()}, {"bytes", size.View()}, {"id", idText.View()}};
    Write(LogLevel::kDebug, "message repeated", fields);
  }

  void NotSent(std::uint64_t type, std::uint64_t peer, std::uint32_t id, const char* reason) {
    std::uint64_t suppressed = 0;
    if (!notSentBound_.Take(host_.NowMs(), &suppressed)) return;
    const detail::Number to(peer);
    const detail::Number idText(id);
    const detail::Number count(suppressed);
    const LogField fields[] = {{"kind", KindOf(type)},
                               {"peer", to.View()},
                               {"id", idText.View()},
                               {"reason", reason},
                               {"suppressed", count.View()},
                               {"consequence", "this use or outcome did not reach the other side; nothing retries it"}};
    Write(LogLevel::kWarning, "message not sent", fields);
  }

  // A handler or the frame call ended in an exception: the call answers nothing and the frame goes on.
  void Failed(const char* where) noexcept {
    const LogField fields[] = {{"where", where}, {"reason", "exception"}};
    Write(LogLevel::kWarning, "item_use call failed", fields);
  }

  void Write(LogLevel level, std::string_view event, std::span<const LogField> fields) noexcept {
    host_.Log(LogRecord{level, event, fields});
  }

  H& host_;
  G& game_;
  Role role_;
  ServerRule server_;
  ClientRule client_;
  UseWatcher watcher_;
  std::uint32_t localUses_ = 0;  // the local uses OnLocalUse has counted, the id mix's counter
  detail::LineBound refusedBound_;
  detail::LineBound notSentBound_;
};

}  // namespace nevr_combat::item_use
