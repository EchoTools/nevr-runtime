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
// <component>_rules.h, with no file of its own); the item-use rule (admission, the idempotence of a repeated id and the server's
// decision), a later piece, is appended to this same header and its cases to item_use_rules_test.cpp. It is platform-free (the
// standard library, nlohmann/json and combat/combat_messages.h) and writes no log line: the edge that takes these messages logs a
// refusal by its token (RefusalName).
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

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

// The same bound the decoder checks, for an encoder's value.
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

}  // namespace nevr_combat::item_use
