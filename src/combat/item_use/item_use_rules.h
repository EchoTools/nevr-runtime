#pragma once

// The item-use messages (docs/adr/0050-combat-message-schema.md sections 3 to 5): message #1 nevr_combat_item_use, which a client
// sends its server when its player uses a carried item, and messages #2 to #5 nevr_combat_veil, nevr_combat_point,
// nevr_combat_teleport and nevr_combat_overcharge, the server's outcome for a use it took, sent to the other peers.
//
//   - item_use (client to server): `item`, one of veil, point, teleport, overcharge (the carried types, "VPTO"), and `id`, the
//     request id the client drew, 1 to 4294967295.
//   - an outcome (server to others): `id` alone, the id of the item_use it answers. The item is not in the body: it is the
//     message's type (OutcomeType), so the four outcomes share one body and one codec.
//
// A body is one JSON object, written with nlohmann::json::dump() and read with its non-throwing parse. Every field is required,
// typed and bounded; a body is never clamped. A missing field, a field of the wrong type (a negative integer included: ADR section 3
// says an integer has "no sign"), a value outside its bound, a word that is not listed and a key the type does not list each have
// their own token, and nothing acts on the message. An encoder refuses what the decoder would refuse and answers an empty string.
//
// This is the item_use component's one rules header (docs/adr/0050-combat-message-schema.md section 10: a component's codec is in its
// <component>_rules.h, with no file of its own): the codec first, then the item-use rule (admission, the idempotence of a repeated id,
// the server's decision and a client's tokens), with its cases in item_use_rules_test.cpp. It is platform-free (the standard library,
// nlohmann/json and combat/combat_messages.h) and writes no log line: the edge that takes these messages logs a refusal by its token
// (RefusalName, RuleRefusalName).
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "combat/combat_messages.h"

namespace nevr_combat::item_use {

// ---- bounds

// The largest body, in bytes (ADR section 2). The same value as nevr::kBroadcastMaxBody (sdk/include/nevr/broadcast.h) and the
// host's kMaxTypedBodyBytes (src/runtime/compat/peer_message_rules.h); the test ties the first.
inline constexpr std::size_t kMaxBodyBytes = 1007;

// `id` (ADR section 5): the request id the client draws, 1 to 4294967295. Zero is never "first" in Cat's ring, so it is refused.
inline constexpr std::uint32_t kMinRequestId = 1;
inline constexpr std::uint32_t kMaxRequestId = std::numeric_limits<std::uint32_t>::max();

// ---- the message types (ADR section 4; the ids are combat_messages.h's)

inline constexpr std::uint64_t kItemUseMessageType = kItemUseType;

// ---- the carried items

enum class Item { kVeil, kPoint, kTeleport, kOvercharge };

// Every item, in the order of the ADR's table (veil, point, teleport, overcharge).
inline constexpr std::array<Item, 4> kItems{{Item::kVeil, Item::kPoint, Item::kTeleport, Item::kOvercharge}};

// The word of an item in the body, or nullptr for a value that is no item.
inline const char* ItemWord(Item item) {
  switch (item) {
    case Item::kVeil: return "veil";
    case Item::kPoint: return "point";
    case Item::kTeleport: return "teleport";
    case Item::kOvercharge: return "overcharge";
  }
  return nullptr;
}

// The message type of the server's outcome for an item (ADR section 4 rows 2 to 5), or 0 for a value that is no item.
inline std::uint64_t OutcomeType(Item item) {
  switch (item) {
    case Item::kVeil: return kVeilType;
    case Item::kPoint: return kPointType;
    case Item::kTeleport: return kTeleportType;
    case Item::kOvercharge: return kOverchargeType;
  }
  return 0;
}

// The item whose outcome has this message type, or nothing for a type that is no item-use outcome.
inline std::optional<Item> ItemOfOutcomeType(std::uint64_t type) {
  for (const Item item : kItems) {
    if (OutcomeType(item) == type) return item;
  }
  return std::nullopt;
}

// ---- field names (ADR section 5; the JSON key is the field name)

inline constexpr const char* kKeyItem = "item";
inline constexpr const char* kKeyId = "id";

inline constexpr std::array<const char*, 2> kUseKeys{{kKeyItem, kKeyId}};
inline constexpr std::array<const char*, 1> kOutcomeKeys{{kKeyId}};

// ---- refusal tokens (ADR section 3: the host's names, then the combat core's body tokens)

enum class Refusal {
  kNone,
  kEmpty,         // no bytes
  kOversize,      // more than kMaxBodyBytes
  kBadBody,       // not JSON, or JSON that is not an object
  kMissingField,  // a field the type lists is absent
  kWrongType,     // a field of the wrong JSON type (a negative or fractional number, a number for a word, a word for an integer)
  kOutOfRange,    // an unsigned integer outside its bound
  kUnknownWord,   // an `item` that is not veil, point, teleport or overcharge
  kUnknownField,  // a key the type does not list
};

inline const char* RefusalName(Refusal r) {
  switch (r) {
    case Refusal::kNone: return "none";
    case Refusal::kEmpty: return "empty";
    case Refusal::kOversize: return "oversize";
    case Refusal::kBadBody: return "bad_body";
    case Refusal::kMissingField: return "missing_field";
    case Refusal::kWrongType: return "wrong_type";
    case Refusal::kOutOfRange: return "out_of_range";
    case Refusal::kUnknownWord: return "unknown_word";
    case Refusal::kUnknownField: return "unknown_field";
  }
  return "unknown";
}

// ---- the two bodies

struct ItemUse {
  Item item = Item::kVeil;
  std::uint32_t id = 0;  // kMinRequestId to kMaxRequestId
};

// The server's outcome for a use it took. Which item it is about is the message type (OutcomeType), not a field.
struct ItemOutcome {
  std::uint32_t id = 0;  // the id of the item_use it answers
};

// A decoded body or a refusal. `value` is meaningful only when `refusal` is kNone.
template <typename T>
struct Parsed {
  Refusal refusal = Refusal::kNone;
  T value{};
};

namespace detail {

// The body's bounds before its fields: an empty body, one over the bound and one that is not a JSON object each have a token.
inline Refusal ParseObject(std::string_view body, nlohmann::json* out) {
  if (body.empty()) return Refusal::kEmpty;
  if (body.size() > kMaxBodyBytes) return Refusal::kOversize;
  // allow_exceptions = false: a body that is not JSON parses to a discarded value, not to a throw.
  *out = nlohmann::json::parse(std::string(body), nullptr, /*allow_exceptions=*/false);
  if (out->is_discarded() || !out->is_object()) return Refusal::kBadBody;
  return Refusal::kNone;
}

// The request id: a JSON integer with no sign and no fraction (is_number_unsigned), kMinRequestId to kMaxRequestId.
inline Refusal ReadId(const nlohmann::json& body, std::uint32_t* out) {
  const auto it = body.find(std::string(kKeyId));
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_number_unsigned()) return Refusal::kWrongType;
  const std::uint64_t v = it->get<std::uint64_t>();
  if (v < kMinRequestId || v > kMaxRequestId) return Refusal::kOutOfRange;
  *out = static_cast<std::uint32_t>(v);
  return Refusal::kNone;
}

// The item word: a JSON string that names one of the four items.
inline Refusal ReadItem(const nlohmann::json& body, Item* out) {
  const auto it = body.find(std::string(kKeyItem));
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_string()) return Refusal::kWrongType;
  const std::string word = it->get<std::string>();
  for (const Item item : kItems) {
    if (word == ItemWord(item)) {
      *out = item;
      return Refusal::kNone;
    }
  }
  return Refusal::kUnknownWord;
}

// A key the type does not list is refused, after the fields were read.
template <std::size_t N>
Refusal CheckKeys(const nlohmann::json& body, const std::array<const char*, N>& allowed) {
  for (const auto& entry : body.items()) {
    bool listed = false;
    for (const char* key : allowed) {
      if (entry.key() == key) listed = true;
    }
    if (!listed) return Refusal::kUnknownField;
  }
  return Refusal::kNone;
}

// The same bound the decoder checks, for an encoder's value and for the item-use rule's ids (the zero-filled ring of ec_rules.h
// never held 0).
inline bool IdInRange(std::uint32_t id) { return id >= kMinRequestId && id <= kMaxRequestId; }

}  // namespace detail

// ---- the codec: encode (empty when the value is refused) and decode (never throws)

/// Writes an item_use body. An id outside its bound, or an item that is none of the four, is refused: the answer is empty.
inline std::string EncodeItemUse(const ItemUse& m) {
  const char* word = ItemWord(m.item);
  if (word == nullptr || !detail::IdInRange(m.id)) return {};
  return nlohmann::json{{kKeyItem, word}, {kKeyId, m.id}}.dump();
}

/// Writes an outcome body (the same for all four items). An id outside its bound is refused: the answer is empty.
inline std::string EncodeItemOutcome(const ItemOutcome& m) {
  if (!detail::IdInRange(m.id)) return {};
  return nlohmann::json{{kKeyId, m.id}}.dump();
}

/// Reads an item_use body. The checks run in the order the code makes them: size, JSON object, `item`, `id`, then the keys the
/// type does not list (ADR 0050 states no order for these checks).
inline Parsed<ItemUse> DecodeItemUse(std::string_view body) {
  Parsed<ItemUse> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  out.refusal = detail::ReadItem(obj, &out.value.item);
  if (out.refusal == Refusal::kNone) out.refusal = detail::ReadId(obj, &out.value.id);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kUseKeys);
  return out;
}

/// Reads an outcome body: the one key `id`.
inline Parsed<ItemOutcome> DecodeItemOutcome(std::string_view body) {
  Parsed<ItemOutcome> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  out.refusal = detail::ReadId(obj, &out.value.id);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kOutcomeKeys);
  return out;
}

// ======== the item-use rule
//
// The item-use rule (docs/adr/0050-combat-message-schema.md sections 3 to 5; messages #1 to #5): what the server does with an
// item_use request from a client, and what a client does with the outcome the server sends back. The codec of the bodies is
// the first half of this header; this half is the decision.
//
//   - The server (ServerRule) takes a request only from a peer in its match. It answers one outcome per request: the message type of
//     the item (OutcomeType) with the request's id, for every other peer of the match ("S to others", ADR section 4). A request id it
//     has already acted on gets no second outcome; that is not a refusal (ADR section 3, "Idempotent").
//   - A client (ClientRule) takes an outcome only from its authority peer, once per id, and each taken outcome adds one token to the
//     item's token block. A client's own use adds a local token for every item except the teleport.
//
// Re-expressed from EchoCombat's rules as the runtime keeps them in src/runtime/patch/ec_rules.h, read and not copied. What it
// counts, which this header follows:
//   - the dedupe ring: the last 32 ids, a message whose id is in the ring has no second effect (BasicState::FirstTime);
//     the ring here keeps (peer, id) pairs (ADR 0050 section 3), so two peers that draw one id are two messages;
//   - the token block of an item: a count and an expiry; a block whose life is over starts again at 0, then one more token, good for
//     1.5 seconds (AddToken, kTokenLife);
//   - the client's own use adds a local token for veil, point and overcharge and none for the teleport (WatchUses: "the teleporting
//     machine shows its own").
// Where it differs, on purpose: the ring holds (peer, id) pairs and not ids alone (a second client that draws the same id is another
// request), a request or an outcome that is refused is not remembered, and time is a millisecond input and never a clock read.
//
// Platform-free: the standard library and the codec. It writes no log line and reads no clock: the edge that binds it (S12) logs the
// decision with the tokens of this header (RuleRefusalName, VerdictName) and passes the time and the peers in. On PC the relay's core
// (item_use.h) runs it, installed by the runtime's item_use_cutover (src/runtime/combat/combat.cpp).

// ---- the rule's bounds

// ADR 0050 section 3, "Idempotent": a receiver keeps the (sender, id) pairs it has acted on, as Cat's ring of 32 kept ids
// (ec_rules.h BasicState::seen); two peers that draw one id are two requests. A request that has left the ring is acted on again.
inline constexpr std::size_t kRememberedRequests = 32;

// A token's life, in milliseconds: ec_rules.h kTokenLife is 15000000 in 100 ns units, 1.5 s.
inline constexpr std::uint64_t kTokenLifeMs = 1500;

// ---- the side that is deciding, and the tokens of a decision

enum class Role { kClient, kServer };

// What a decision came to. A duplicate is neither granted nor refused: the request or outcome was already acted on.
enum class Verdict { kGranted, kDuplicate, kRefused };

inline const char* VerdictName(Verdict v) {
  switch (v) {
    case Verdict::kGranted: return "granted";
    case Verdict::kDuplicate: return "duplicate";
    case Verdict::kRefused: return "refused";
  }
  return "unknown";
}

// The rule's refusal tokens, in the host's spelling (ADR section 3: wrong_sender, not_for_server, not_for_client, unknown_type) and the
// combat core's (out_of_range). The codec's own tokens (Refusal) are given before a body reaches this rule.
enum class RuleRefusal {
  kNone,
  kWrongSender,   // the server: the sender is not a peer of its match. A client: the sender is not its authority peer.
  kNotForServer,  // a server received one of the four outcomes
  kNotForClient,  // a client received an item_use request
  kUnknownType,   // a message type that is none of the five
  kOutOfRange,    // an id of 0 (the ring's "empty" value), or an item that is none of the four: a decoded body holds neither
};

inline const char* RuleRefusalName(RuleRefusal r) {
  switch (r) {
    case RuleRefusal::kNone: return "none";
    case RuleRefusal::kWrongSender: return "wrong_sender";
    case RuleRefusal::kNotForServer: return "not_for_server";
    case RuleRefusal::kNotForClient: return "not_for_client";
    case RuleRefusal::kUnknownType: return "unknown_type";
    case RuleRefusal::kOutOfRange: return "out_of_range";
  }
  return "unknown";
}

/// The combat core's refusal of a message by its direction (ADR section 4: the host's Admit first, then the direction). The server
/// takes the item_use request only, a client the four outcomes only; any other type is unknown to the item-use rule.
inline RuleRefusal DirectionRefusal(Role role, std::uint64_t type) {
  const bool isUse = type == kItemUseMessageType;
  const bool isOutcome = ItemOfOutcomeType(type).has_value();
  if (!isUse && !isOutcome) return RuleRefusal::kUnknownType;
  if (role == Role::kServer) return isUse ? RuleRefusal::kNone : RuleRefusal::kNotForServer;
  return isOutcome ? RuleRefusal::kNone : RuleRefusal::kNotForClient;
}

namespace detail {

// A request id is acted on once. The last kRememberedRequests (peer, id) pairs are kept; the oldest is overwritten first.
class RequestRing {
 public:
  /// True when the pair is not in the ring, and then it is in. False (and nothing changes) when it is already there.
  bool FirstTime(std::uint64_t peer, std::uint32_t id) {
    for (const Entry& e : entries_) {
      if (e.used && e.peer == peer && e.id == id) return false;
    }
    entries_[next_] = Entry{true, peer, id};
    next_ = (next_ + 1) % kRememberedRequests;
    return true;
  }

 private:
  struct Entry {
    bool used = false;
    std::uint64_t peer = 0;
    std::uint32_t id = 0;
  };
  std::array<Entry, kRememberedRequests> entries_{};
  std::size_t next_ = 0;
};

}  // namespace detail

// ---- the server

/// Whether a use of `item` on this machine adds a token to this machine's own block: every item but the teleport (the teleporting
/// machine shows its own effect and holds no token: Cat claims this, unconfirmed; the code that does it is veilnet.cpp's carried branch
/// and ec_rules.h WatchUses, which skip 'T', and the reason is veilnet.cpp's header comment). The server's own page and a client's own use follow it alike.
inline bool LocalUseGivesToken(Item item) { return item != Item::kTeleport; }

/// What the server decided for one request. Act on it by `verdict`: kGranted means send `outcomeType` with an EncodeItemOutcome body
/// of `id` to each of `recipients` and, when `serverToken`, add one token for `item` to the server's own block; kDuplicate and
/// kRefused send nothing and add nothing.
struct UseDecision {
  Verdict verdict = Verdict::kRefused;
  RuleRefusal refusal = RuleRefusal::kNone;  // set when verdict is kRefused
  Item item = Item::kVeil;                   // the request's item (every verdict but a refusal for an item that is none of the four)
  std::uint32_t id = 0;                      // the request's id
  std::uint64_t outcomeType = 0;             // OutcomeType(item) when granted, else 0
  std::vector<std::uint64_t> recipients;     // the match's peers but the sender, when granted
  bool serverToken = false;                  // when granted: the server's own block takes a token too (LocalUseGivesToken)
};

class ServerRule {
 public:
  /// Decides one decoded request from `sender`. `matchPeers` are the peers of the server's match (the host's MatchView::peers); the
  /// sender must be one of them. Order of the checks: the sender, the request's values, then the ring.
  UseDecision Decide(std::uint64_t sender, std::span<const std::uint64_t> matchPeers, const ItemUse& use) {
    UseDecision out;
    out.item = use.item;
    out.id = use.id;
    bool inMatch = false;
    for (const std::uint64_t p : matchPeers) {
      if (p == sender) inMatch = true;
    }
    if (!inMatch) {
      out.refusal = RuleRefusal::kWrongSender;
      return out;
    }
    const std::uint64_t outcomeType = OutcomeType(use.item);
    if (outcomeType == 0 || !detail::IdInRange(use.id)) {
      out.refusal = RuleRefusal::kOutOfRange;
      return out;
    }
    if (!ring_.FirstTime(sender, use.id)) {
      out.verdict = Verdict::kDuplicate;
      return out;
    }
    out.verdict = Verdict::kGranted;
    out.outcomeType = outcomeType;
    out.serverToken = LocalUseGivesToken(use.item);
    for (const std::uint64_t p : matchPeers) {
      if (p != sender) out.recipients.push_back(p);
    }
    return out;
  }

 private:
  detail::RequestRing ring_;
};

// ---- the client

/// An item's token block (ec_rules.h: +00 u32 count, +08 u64 expiry). `expiryMs` is on the caller's millisecond clock.
struct TokenBlock {
  std::uint32_t count = 0;
  std::uint64_t expiryMs = 0;
};

/// What a client decided for one outcome. A token was added only when verdict is kGranted.
struct OutcomeDecision {
  Verdict verdict = Verdict::kRefused;
  RuleRefusal refusal = RuleRefusal::kNone;  // set when verdict is kRefused
  Item item = Item::kVeil;                   // the item whose outcome it is, when the message type is one of the four
  std::uint32_t id = 0;
  TokenBlock block;                          // the item's block after the decision
};

class ClientRule {
 public:
  /// Decides one decoded outcome of message type `type` from `sender` at `nowMs`. `authority` is the server's peer (empty when no session
  /// has one: nothing is taken). Order of the checks: the sender, the direction, the id, then the ring.
  OutcomeDecision Decide(std::uint64_t sender, std::optional<std::uint64_t> authority, std::uint64_t type, const ItemOutcome& outcome,
                         std::uint64_t nowMs) {
    OutcomeDecision out;
    out.id = outcome.id;
    if (!authority || sender != *authority) {
      out.refusal = RuleRefusal::kWrongSender;
      return out;
    }
    const RuleRefusal direction = DirectionRefusal(Role::kClient, type);
    if (direction != RuleRefusal::kNone) {
      out.refusal = direction;
      return out;
    }
    const std::optional<Item> item = ItemOfOutcomeType(type);
    out.item = *item;
    if (!detail::IdInRange(outcome.id)) {
      out.refusal = RuleRefusal::kOutOfRange;
      return out;
    }
    if (!ring_.FirstTime(sender, outcome.id)) {
      out.verdict = Verdict::kDuplicate;
      out.block = blocks_[Index(*item)];
      return out;
    }
    AddToken(*item, nowMs);
    out.verdict = Verdict::kGranted;
    out.block = blocks_[Index(*item)];
    return out;
  }

  /// The client's own use of `item` at `nowMs`: a local token for every item but the teleport. True when one was added.
  bool NoteLocalUse(Item item, std::uint64_t nowMs) {
    if (!LocalUseGivesToken(item)) return false;
    AddToken(item, nowMs);
    return true;
  }

  /// Whether the client's own use of the item adds a local token (ec_rules.h WatchUses: not for the teleport).
  static bool LocalUseGivesToken(Item item) { return item_use::LocalUseGivesToken(item); }

  /// The item's block as last written.
  TokenBlock Block(Item item) const { return blocks_[Index(item)]; }

  /// The tokens the item holds at `nowMs`: its count while its life lasts, 0 at its expiry and after.
  std::uint32_t TokensAt(Item item, std::uint64_t nowMs) const {
    const TokenBlock& b = blocks_[Index(item)];
    return nowMs < b.expiryMs ? b.count : 0;
  }

 private:
  static std::size_t Index(Item item) { return static_cast<std::size_t>(item); }

  // ec_rules.h AddToken: a block whose life is over starts again at 0; then one more token, good for kTokenLifeMs.
  void AddToken(Item item, std::uint64_t nowMs) {
    TokenBlock& b = blocks_[Index(item)];
    if (nowMs >= b.expiryMs) b.count = 0;
    ++b.count;
    b.expiryMs = nowMs + kTokenLifeMs;
  }

  detail::RequestRing ring_;
  std::array<TokenBlock, kItems.size()> blocks_{};
};

// ---- where a client's own use is seen
//
// A client's own player uses an item, and this machine sees it in one of three ways (docs/adr/0039-one-owner-per-game-behaviour.md):
//   - the veil and the point: the game's ability cooldown node, which runs on the machine of the player who fires the ability
//     (combat/item_use/cooldown_node_use_rules.h; the relay's OnLocalUse takes the use). Their counters (the EC page's kVeilUse and
//     kPointUse) were bumped by the barrier copies' send hook, which the game does not reach (rig run A1 of 3 Dec: with UMBRAL VEIL
//     equipped the node ran and the counter never moved), so no counter of theirs is read;
//   - the teleport: the translocator script's teleport node bumps its counter (combat/loc/loc_script_rules.h kCounterRva, the EC page's
//     kLocUse), and the relay watches that one counter (UseWatcher);
//   - the overcharge: POWER BOOST's use is its own typed message (combat/overcharge), taken from the same cooldown node. Nothing
//     writes its counter, so the relay reads none.
// The watcher below reads the counters on each pass, and for each watched one that moved it draws a request id and answers one use.
// It decides; the edge reads the counters, sends the request and adds the local token (LocalUseGivesToken).

/// Whether the relay watches the item's use counter: the teleport's only.
inline constexpr bool UseFromCounter(Item item) { return item == Item::kTeleport; }

/// Whether the item's use is taken from the game's cooldown node through the relay's OnLocalUse: the veil and the point.
inline constexpr bool UseFromNode(Item item) { return item == Item::kVeil || item == Item::kPoint; }
//
// Re-expressed from ec_rules.h WatchUses, read and not copied. What it keeps: the id mix (tick, process id, the counter's value and
// the item's index), and one use for each counter that moved however far it moved. What it changes, on purpose: an id of 0 is never
// drawn (ADR section 5 refuses it, and the ring's zero fill never held it), and the watcher does not remember its own id, because a
// relay never comes back to the peer whose request it answers.

// The id mix: the tick in milliseconds times Knuth's multiplicative hash constant, the process id shifted into the top half, the counter's
// value, and the item's index, combined with XOR. The constant and the shift are ec_rules.h's own; the test ties both.
inline constexpr std::uint32_t kIdMixMultiplier = 2654435761U;
inline constexpr unsigned kIdMixProcessShift = 16;

/// The request id for a use: ec_rules.h's mix, with 0 replaced by kMinRequestId (an id has to be fresh, not any particular value).
inline std::uint32_t DrawRequestId(std::uint32_t tickMs, std::uint32_t processId, std::uint32_t useCount, Item item) {
  const std::uint32_t mixed = (tickMs * kIdMixMultiplier) ^ (processId << kIdMixProcessShift) ^ useCount ^ static_cast<std::uint32_t>(item);
  return mixed == 0 ? kMinRequestId : mixed;
}

/// The four use counters, indexed by Item (veil, point, teleport, overcharge).
using UseCounters = std::array<std::uint32_t, kItems.size()>;

/// One use the watcher saw: the item and the id drawn for its request.
struct Use {
  Item item = Item::kVeil;
  std::uint32_t id = 0;
};

/// What one pass saw: `count` uses in `uses`, in item order (at most one for each item).
struct UsePass {
  std::array<Use, kItems.size()> uses{};
  std::size_t count = 0;
};

class UseWatcher {
 public:
  /// `counters` are the values the four counters hold now: a use is a change from them, so what happened before the watcher began is none.
  explicit UseWatcher(const UseCounters& counters) : seen_(counters) {}

  /// One pass at `tickMs` (a millisecond clock, wrapping at 32 bits) in process `processId`. Each counter whose value differs from the
  /// last pass's is one use of its item, and the pass remembers the new value.
  UsePass Observe(const UseCounters& counters, std::uint32_t tickMs, std::uint32_t processId) {
    UsePass pass;
    for (const Item item : kItems) {
      const std::size_t k = static_cast<std::size_t>(item);
      if (counters[k] == seen_[k]) continue;
      seen_[k] = counters[k];
      pass.uses[pass.count++] = Use{item, DrawRequestId(tickMs, processId, counters[k], item)};
    }
    return pass;
  }

 private:
  UseCounters seen_;
};

// ---- how often (ADR section 7)

// A combat type is counted for each (peer, type): at most this many messages in this window, the host's own per-peer bound applied to
// each type (runtime/compat/peer_dispatch_rules.h kCombatTypePerWindow and kCombatWindowMs, which a combat library cannot include; the
// binding's test ties the two). The use rate itself is the tac mods' cooldowns, which were not read (ADR "What is not known").
inline constexpr std::uint32_t kRatePerWindow = 10;
inline constexpr std::uint64_t kRateWindowMs = 10000;

// ---- what a log line calls a message

/// The word `kind` carries in a log line for one of the five types: the message's name without `nevr_combat_`. "unknown" for any other.
inline const char* KindOf(std::uint64_t type) {
  if (type == kItemUseMessageType) return "item_use";
  const std::optional<Item> item = ItemOfOutcomeType(type);
  return item ? ItemWord(*item) : "unknown";
}

}  // namespace nevr_combat::item_use
