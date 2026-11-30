// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its pure rules (WouldKill, Survivable,
// SelfDamageTick, Hooked_Send's bonus) and the server's window and link table, which replace its AddBuff, EndBuff and AddBoost.
// POWER BOOST's OVERCHARGE messages and the server's rule for them (docs/adr/0050-combat-message-schema.md sections 4, 5, 7).
//
// Three requests travel from a client to the server, and the server's outcome travels back to the other peers:
//   - nevr_combat_overcharge_use (#13): the sender used POWER BOOST. It names the sender's own damageable and the claimed
//     reduction and seconds of the use.
//   - nevr_combat_overcharge_link (#14): a teammate entered the sender's cone. It names the target's damageable.
//   - nevr_combat_overcharge_unlink (#15): that teammate left the cone. It names the target's damageable.
//   - nevr_combat_overcharge (#5): the server's outcome for a carried use, relayed to the other peers. It names the request id.
//
// This header holds the codec of those four bodies (each a JSON object, written with nlohmann::json::dump and read with its
// non-throwing parse; ADR section 2) and the rule the server applies to the requests: a use opens the sender's window for its
// seconds, a link names a target inside an open window, an unlink removes one, and the damage reduction a target gets comes from
// the server's own table, never from a field of a message (ADR section 4 row 13, section 5 `dr_permille`).
//
// The codec refuses, never clamps (ADR section 3): a missing field, a field of the wrong type, a value outside its bound and a
// key the type does not list each give their own token, and nothing acts on the message. Encoders refuse what a decoder would
// refuse and answer an empty string, so a sender never sends such a body.
//
// Admission is not here. The host decides who may send a message (peer_message_rules.h `Admit`) before a body is read; this header
// takes the peer ids the platform has already admitted. It is platform-free: the standard library and nlohmann::json only. The
// four ids are in combat/combat_messages.h, which the edge that takes these messages dispatches by; this header does not use them.
// It logs nothing (the core writes no record here; the edge that takes these messages writes them).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace nevr_combat::overcharge {

// ---- bounds (ADR 0050 section 2 for the body, section 5 for the fields, section 7 for the tables)

// The largest body, in bytes. ADR section 2; the same value as nevr::kBroadcastMaxBody (sdk/include/nevr/broadcast.h) and
// kMaxTypedBodyBytes (src/runtime/compat/peer_message_rules.h). A test ties it to the SDK constant.
inline constexpr std::size_t kMaxBodyBytes = 1007;

// `damageable` is a 32-bit handle (ADR section 5). 4294967295 is SlotDamageable's "no player in that slot": refused.
inline constexpr std::uint32_t kNoDamageable = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint32_t kMinDamageable = 0;
inline constexpr std::uint32_t kMaxDamageable = kNoDamageable - 1;
// A damageable's index is its low 16 bits (powerboost.cpp Hooked_Damage, & 0xffff).
inline constexpr std::uint32_t kDamageableIndexMask = 0xffffu;

// `dr_permille` is a reduction in thousandths, 0 to 999 (ADR section 5; Marker::drPermille in powerboost_rules.h).
inline constexpr std::uint32_t kMaxPermille = 999;

// `seconds` is 0 to 999 on a use (Marker::seconds) and 1 to 999 on a link: the use's seconds left, at least 1 (LeftSeconds).
inline constexpr std::uint32_t kMaxSeconds = 999;
inline constexpr std::uint32_t kMinLinkSeconds = 1;
inline constexpr std::uint64_t kMsPerSecond = 1000;

// The outcome's `id` is the request id the client drew: 1 to 4294967295 (ADR section 5; zero is never "first").
inline constexpr std::uint32_t kMinRequestId = 1;
inline constexpr std::uint32_t kMaxRequestId = std::numeric_limits<std::uint32_t>::max();

// The rule's tables. The peers: the host's AcceptLimiter remembers kMaxPeers = 32 peers (peer_message_rules.h). The links: a
// bubble holds kLinksPerBubble = 8 targets and the table holds kBubbles = 8 bubbles (powerboost_rules.h), so 64 targets; ADR
// section 7 states that count for one client.
inline constexpr std::size_t kMaxPeers = 32;
inline constexpr std::size_t kMaxLinks = 64;

// DECISION (ADR 0050 leaves the server's own reduction open: "Whether the server ... checks dr_permille and seconds against its own
// POWER BOOST settings instead of taking the client's"). The server reduces damage by this permille for each target in an open
// window, whatever the messages claim. The value is the stock tuning, ability_properties.buff.dr = 0.09
// (src/core/combat_balance/balance_values.h, ability_properties.buff.dr). Cat's server loads the real value from the client's marker
// (src/runtime/combat/powerboost.cpp, `g_dr_permille = m.drPermille`), which is the claim this rule refuses to use. No buff.dr
// setting is shipped (src/runtime/combat/shipped_settings.h maps none; src/runtime/tests/test_combat_shipped_settings.cpp
// asserts it), so nothing configurable exists yet and the constant stays; a follow-up (#2802) takes the reduction as a
// parameter from the loaded buff.dr.
inline constexpr std::uint32_t kServerDamageReductionPermille = 90;

// ---- field names (ADR section 5; the JSON key is the field name)

inline constexpr const char* kKeyDamageable = "damageable";
inline constexpr const char* kKeyDrPermille = "dr_permille";
inline constexpr const char* kKeySeconds = "seconds";
inline constexpr const char* kKeyRez = "rez";
inline constexpr const char* kKeyId = "id";

inline constexpr std::array<const char*, 4> kUseKeys{{kKeyDamageable, kKeyDrPermille, kKeySeconds, kKeyRez}};
inline constexpr std::array<const char*, 4> kLinkKeys{{kKeyDamageable, kKeyDrPermille, kKeySeconds, kKeyRez}};
inline constexpr std::array<const char*, 1> kUnlinkKeys{{kKeyDamageable}};
inline constexpr std::array<const char*, 1> kOutcomeKeys{{kKeyId}};

// ---- refusal tokens (ADR section 3: the host's names, then the combat core's body and rule tokens)

enum class Refusal {
  kNone,
  kEmpty,         // no bytes
  kOversize,      // more than kMaxBodyBytes
  kBadBody,       // not JSON, or JSON that is not an object
  kMissingField,  // a field the type lists is absent
  kWrongType,     // a field of the wrong JSON type (a signed or fractional number, a string, a number for a flag)
  kOutOfRange,    // a field outside its bound, or a damageable that is "no player"
  kUnknownField,  // a key the type does not list
  kNotActive,     // a link from a peer with no open overcharge window (a rule token, not in the body)
  kTableFull,     // a link past kMaxLinks targets for one peer (a rule token)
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
    case Refusal::kUnknownField: return "unknown_field";
    case Refusal::kNotActive: return "not_active";
    case Refusal::kTableFull: return "table_full";
  }
  return "unknown";
}

// ---- the four bodies

struct OverchargeUse {
  std::uint32_t damageable = 0;  // the sender's own player's handle
  std::uint32_t drPermille = 0;  // the sender's claim: recorded, never used for a reduction
  std::uint32_t seconds = 0;
  bool rez = false;
};

struct OverchargeLink {
  std::uint32_t damageable = 0;  // the target's handle
  std::uint32_t drPermille = 0;  // the sender's claim
  std::uint32_t seconds = 0;     // the use's seconds left, at least kMinLinkSeconds
  bool rez = false;
};

struct OverchargeUnlink {
  std::uint32_t damageable = 0;  // the target's handle
};

struct OverchargeOutcome {
  std::uint32_t id = 0;  // the request id of the item use the server took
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

// One integer field: a JSON integer with no sign and no fraction (is_number_unsigned), inside [lo, hi].
inline Refusal ReadUnsigned(const nlohmann::json& body, const char* key, std::uint64_t lo, std::uint64_t hi,
                            std::uint32_t* out) {
  const auto it = body.find(std::string(key));
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_number_unsigned()) return Refusal::kWrongType;
  const std::uint64_t v = it->get<std::uint64_t>();
  if (v < lo || v > hi) return Refusal::kOutOfRange;
  *out = static_cast<std::uint32_t>(v);
  return Refusal::kNone;
}

// One flag: JSON true or false, never 0 or 1 (ADR section 3).
inline Refusal ReadFlag(const nlohmann::json& body, const char* key, bool* out) {
  const auto it = body.find(std::string(key));
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_boolean()) return Refusal::kWrongType;
  *out = it->get<bool>();
  return Refusal::kNone;
}

// A key the type does not list is refused, after the fields were read (ADR section 3's order).
template <std::size_t N>
Refusal CheckKeys(const nlohmann::json& body, const std::array<const char*, N>& allowed) {
  for (const auto& item : body.items()) {
    bool listed = false;
    for (const char* key : allowed) {
      if (item.key() == key) listed = true;
    }
    if (!listed) return Refusal::kUnknownField;
  }
  return Refusal::kNone;
}

// The same bound the decoder checks, for an encoder's value.
inline Refusal CheckUnsigned(std::uint64_t v, std::uint64_t lo, std::uint64_t hi) {
  return (v < lo || v > hi) ? Refusal::kOutOfRange : Refusal::kNone;
}

// The encoder's last step: the dump, when it fits the bound. Empty otherwise.
inline std::string Finish(const nlohmann::json& body) {
  std::string out = body.dump();
  if (out.size() > kMaxBodyBytes) return {};
  return out;
}

inline Refusal ValidateUse(const OverchargeUse& m) {
  Refusal r = CheckUnsigned(m.damageable, kMinDamageable, kMaxDamageable);
  if (r == Refusal::kNone) r = CheckUnsigned(m.drPermille, 0, kMaxPermille);
  if (r == Refusal::kNone) r = CheckUnsigned(m.seconds, 0, kMaxSeconds);
  return r;
}

inline Refusal ValidateLink(const OverchargeLink& m) {
  Refusal r = CheckUnsigned(m.damageable, kMinDamageable, kMaxDamageable);
  if (r == Refusal::kNone) r = CheckUnsigned(m.drPermille, 0, kMaxPermille);
  if (r == Refusal::kNone) r = CheckUnsigned(m.seconds, kMinLinkSeconds, kMaxSeconds);
  return r;
}

}  // namespace detail

// ---- the codec: encode (empty when the value is refused) and decode (never throws)

inline std::string EncodeOverchargeUse(const OverchargeUse& m) {
  if (detail::ValidateUse(m) != Refusal::kNone) return {};
  return detail::Finish(nlohmann::json{{kKeyDamageable, m.damageable}, {kKeyDrPermille, m.drPermille},
                                       {kKeySeconds, m.seconds}, {kKeyRez, m.rez}});
}

inline std::string EncodeOverchargeLink(const OverchargeLink& m) {
  if (detail::ValidateLink(m) != Refusal::kNone) return {};
  return detail::Finish(nlohmann::json{{kKeyDamageable, m.damageable}, {kKeyDrPermille, m.drPermille},
                                       {kKeySeconds, m.seconds}, {kKeyRez, m.rez}});
}

inline std::string EncodeOverchargeUnlink(const OverchargeUnlink& m) {
  if (detail::CheckUnsigned(m.damageable, kMinDamageable, kMaxDamageable) != Refusal::kNone) return {};
  return detail::Finish(nlohmann::json{{kKeyDamageable, m.damageable}});
}

inline std::string EncodeOverchargeOutcome(const OverchargeOutcome& m) {
  if (detail::CheckUnsigned(m.id, kMinRequestId, kMaxRequestId) != Refusal::kNone) return {};
  return detail::Finish(nlohmann::json{{kKeyId, m.id}});
}

inline Parsed<OverchargeUse> DecodeOverchargeUse(std::string_view body) {
  Parsed<OverchargeUse> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  OverchargeUse& m = out.value;
  out.refusal = detail::ReadUnsigned(obj, kKeyDamageable, kMinDamageable, kMaxDamageable, &m.damageable);
  if (out.refusal == Refusal::kNone) {
    out.refusal = detail::ReadUnsigned(obj, kKeyDrPermille, 0, kMaxPermille, &m.drPermille);
  }
  if (out.refusal == Refusal::kNone) out.refusal = detail::ReadUnsigned(obj, kKeySeconds, 0, kMaxSeconds, &m.seconds);
  if (out.refusal == Refusal::kNone) out.refusal = detail::ReadFlag(obj, kKeyRez, &m.rez);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kUseKeys);
  return out;
}

inline Parsed<OverchargeLink> DecodeOverchargeLink(std::string_view body) {
  Parsed<OverchargeLink> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  OverchargeLink& m = out.value;
  out.refusal = detail::ReadUnsigned(obj, kKeyDamageable, kMinDamageable, kMaxDamageable, &m.damageable);
  if (out.refusal == Refusal::kNone) {
    out.refusal = detail::ReadUnsigned(obj, kKeyDrPermille, 0, kMaxPermille, &m.drPermille);
  }
  if (out.refusal == Refusal::kNone) {
    out.refusal = detail::ReadUnsigned(obj, kKeySeconds, kMinLinkSeconds, kMaxSeconds, &m.seconds);
  }
  if (out.refusal == Refusal::kNone) out.refusal = detail::ReadFlag(obj, kKeyRez, &m.rez);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kLinkKeys);
  return out;
}

inline Parsed<OverchargeUnlink> DecodeOverchargeUnlink(std::string_view body) {
  Parsed<OverchargeUnlink> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  out.refusal = detail::ReadUnsigned(obj, kKeyDamageable, kMinDamageable, kMaxDamageable, &out.value.damageable);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kUnlinkKeys);
  return out;
}

inline Parsed<OverchargeOutcome> DecodeOverchargeOutcome(std::string_view body) {
  Parsed<OverchargeOutcome> out;
  nlohmann::json obj;
  out.refusal = detail::ParseObject(body, &obj);
  if (out.refusal != Refusal::kNone) return out;
  out.refusal = detail::ReadUnsigned(obj, kKeyId, kMinRequestId, kMaxRequestId, &out.value.id);
  if (out.refusal == Refusal::kNone) out.refusal = detail::CheckKeys(obj, kOutcomeKeys);
  return out;
}

// ---- the rule: the server's per-peer overcharge window and link table, and the reduction it applies

class OverchargeRules {
 public:
  // A use from `peer` opens its window for `use.seconds` from `nowMs`, and replaces an open one (the window ends at the new time).
  // The claimed reduction is recorded and never read for the reduction (DamageReductionPermille).
  Refusal Use(std::uint64_t peer, const OverchargeUse& use, std::uint64_t nowMs) {
    const Refusal refused = detail::ValidateUse(use);
    if (refused != Refusal::kNone) return refused;
    Player* p = Find(peer);
    if (p == nullptr) p = Claim(peer);
    // A window that has ended, though Tick has not closed it, gives up its links: a link belongs to the window it was made in.
    // A use while the window is still open keeps its links (the teammates stay linked in the cone); only the window's end moves.
    if (!Active(*p, nowMs)) {
      p->links = {};
      p->linkCount = 0;
    }
    p->endMs = nowMs + static_cast<std::uint64_t>(use.seconds) * kMsPerSecond;
    p->self = use.damageable;
    p->claimedPermille = use.drPermille;
    ++useSerial_;  // a new use: Cat keys the first link to its use (g_last_use), so a link made in a later use starts a new first time
    return Refusal::kNone;
  }

  // A link from `peer` to `damageable`: only inside the peer's open window (kNotActive otherwise), and at most kMaxLinks targets.
  // Naming a target already linked has no second effect: its first link and its rez stand (Cat's AddBuff, which keeps a running buff).
  // `rez` is the link's own cheat-death flag, which Cat's Hooked_Heal passes to AddBuff for a link marker. No reduction is read from it.
  Refusal Link(std::uint64_t peer, std::uint32_t damageable, bool rez, std::uint64_t nowMs) {
    if (detail::CheckUnsigned(damageable, kMinDamageable, kMaxDamageable) != Refusal::kNone) return Refusal::kOutOfRange;
    Player* found = Find(peer);
    if (found == nullptr || !Active(*found, nowMs)) return Refusal::kNotActive;
    Player& p = *found;
    for (std::size_t i = 0; i < p.linkCount; ++i) {
      if (p.links[i] == damageable) return Refusal::kNone;
    }
    if (p.linkCount == kMaxLinks) return Refusal::kTableFull;
    p.links[p.linkCount] = damageable;
    ++p.linkCount;
    RememberLink(p, damageable, rez, nowMs);
    return Refusal::kNone;
  }

  // Whether cheat death holds for `damageable` now: an open window links it with a rez, and the hold runs from that first link in the use
  // until kCheatDeathWindowMs after it (CheatDeathHolds, below). A window's own user is never linked by that window, so it has none.
  bool CheatDeathHoldsFor(std::uint32_t damageable, std::uint64_t nowMs) const;

  // An unlink removes the target from the peer's links. A target that is not linked has no effect.
  void Unlink(std::uint64_t peer, std::uint32_t damageable) {
    Player* p = Find(peer);
    if (p == nullptr) return;
    for (std::size_t i = 0; i < p->linkCount; ++i) {
      if (p->links[i] != damageable) continue;
      p->links[i] = p->links[p->linkCount - 1];
      --p->linkCount;
      return;
    }
  }

  // Ends the windows whose time has come, and forgets their links. A query at or after a window's end gives no reduction, claim
  // or link whether or not Tick has run. Once Tick has run, the end is kept: a query at an earlier time also sees that window as
  // ended. So the times passed to this rule must not go back, which is what makes Tick's effect the same as the query's.
  void Tick(std::uint64_t nowMs) {
    for (Player& p : players_) {
      if (p.occupied && nowMs >= p.endMs) p = Player{};
    }
  }

  // The damage reduction the server applies to `damageable` now, in permille: the server's own table, for the target of an
  // open window (the user's own handle, or a teammate the window linked), and 0 otherwise. Reads no message field.
  std::uint32_t DamageReductionPermille(std::uint32_t damageable, std::uint64_t nowMs) const {
    if (damageable == kNoDamageable) return 0;
    for (const Player& p : players_) {
      if (!Active(p, nowMs)) continue;
      if (p.self == damageable) return kServerDamageReductionPermille;
      for (std::size_t i = 0; i < p.linkCount; ++i) {
        if (p.links[i] == damageable) return kServerDamageReductionPermille;
      }
    }
    return 0;
  }

  bool WindowOpen(std::uint64_t peer, std::uint64_t nowMs) const {
    const Player* p = Find(peer);
    return p != nullptr && Active(*p, nowMs);
  }

  // True while the use made for `damageable` is open at nowMs. Cat's damage boost (powerboost.cpp Hooked_Damage) matches the damageable by
  // its low 16 bits, so this does too; kNoDamageable names no damageable, and its low 16 bits would match another, so it is refused.
  bool SelfOpen(std::uint32_t damageable, std::uint64_t nowMs) const {
    if (damageable == kNoDamageable) return false;
    for (const Player& p : players_) {
      if (Active(p, nowMs) && (p.self & kDamageableIndexMask) == (damageable & kDamageableIndexMask)) return true;
    }
    return false;
  }

  // Calls `f(peer, damageable, endMs)` for the user of each window open at nowMs: the peer that opened it, the damageable its use named and the time the window ends. The
  // self-cost clock (self_cost.h) reads the windows through this, so it keeps no second record of who used OVERCHARGE. A user whose handle is
  // kNoDamageable is skipped, as SelfOpen skips it.
  template <class F>
  void ForEachOpenSelf(std::uint64_t nowMs, F&& f) const {
    for (const Player& p : players_) {
      if (!Active(p, nowMs) || p.self == kNoDamageable) continue;
      f(p.peer, p.self, p.endMs);
    }
  }

  // The claim of the peer's last accepted use while its window is open at nowMs; 0 when the peer has no open window, whether or
  // not Tick has closed an expired one. Recorded for the log, never read for a reduction.
  std::uint32_t ClaimedDrPermille(std::uint64_t peer, std::uint64_t nowMs) const {
    const Player* p = Find(peer);
    return p != nullptr && Active(*p, nowMs) ? p->claimedPermille : 0;
  }

  // The number of links the peer's window holds at nowMs; 0 when the peer has no open window, whether or not Tick has closed an
  // expired one. The same window check as ClaimedDrPermille and WindowOpen.
  std::size_t LinkCount(std::uint64_t peer, std::uint64_t nowMs) const {
    const Player* p = Find(peer);
    return p != nullptr && Active(*p, nowMs) ? p->linkCount : 0;
  }

 private:
  // The first link a use remembers for one target: when the target was first linked in its use (Cat's FirstLink), the use it was linked in
  // (Cat's f.use, here useSerial_), and the rez of its latest link (Cat's buff.rez). A stamp outlives the link, so an unlink and a relink in
  // the same use keep the first time; a relink in a later use starts a new one. Cat's grace is firstMs + kCheatDeathWindowMs, computed in
  // CheatDeathHoldsFor and not stored, so no second field can disagree with the first time.
  struct Stamp {
    bool occupied = false;
    std::uint32_t damageable = 0;
    std::uint64_t firstMs = 0;
    bool rez = false;
    std::uint64_t use = 0;
  };

  struct Player {
    bool occupied = false;
    std::uint64_t peer = 0;
    std::uint64_t endMs = 0;
    std::uint32_t self = 0;
    std::uint32_t claimedPermille = 0;
    std::array<std::uint32_t, kMaxLinks> links{};
    std::size_t linkCount = 0;
    std::array<Stamp, kMaxLinks> stamps{};
  };

  static bool Active(const Player& p, std::uint64_t nowMs) { return p.occupied && nowMs < p.endMs; }

  // Whether `damageable` is linked by p's window, open at nowMs.
  static bool Linked(const Player& p, std::uint32_t damageable, std::uint64_t nowMs) {
    if (!Active(p, nowMs)) return false;
    for (std::size_t i = 0; i < p.linkCount; ++i) {
      if (p.links[i] == damageable) return true;
    }
    return false;
  }

  static Stamp* FindStamp(Player& p, std::uint32_t damageable) {
    for (Stamp& s : p.stamps) {
      if (s.occupied && s.damageable == damageable) return &s;
    }
    return nullptr;
  }

  static const Stamp* FindStamp(const Player& p, std::uint32_t damageable) {
    for (const Stamp& s : p.stamps) {
      if (s.occupied && s.damageable == damageable) return &s;
    }
    return nullptr;
  }

  // The slot for a new target's stamp: a free one, else one whose target is not linked now. The free-slot loop runs first, so a free slot is
  // taken whenever one exists. When none exists, the table has kMaxLinks slots and at most kMaxLinks targets are linked (the new one
  // included), so one slot belongs to an unlinked target and the second loop returns. The last line is therefore unreachable while the
  // loops run in this order; with the free-slot loop removed, it can be reached.
  Stamp* StampSlot(Player& p, std::uint64_t nowMs) {
    for (Stamp& s : p.stamps) {
      if (!s.occupied) return &s;
    }
    for (Stamp& s : p.stamps) {
      if (!Linked(p, s.damageable, nowMs)) return &s;
    }
    return &p.stamps[0];
  }

  // Stamps a link. In the same use as the stamp, the first time stands and the rez is the latest link's. In a later use (or with no stamp),
  // this link starts a new first time: Cat's FirstLink returns the stored time only for the same use.
  void RememberLink(Player& p, std::uint32_t damageable, bool rez, std::uint64_t nowMs) {
    Stamp* s = FindStamp(p, damageable);
    if (s != nullptr && s->use == useSerial_) {
      s->rez = rez;
      return;
    }
    if (s == nullptr) s = StampSlot(p, nowMs);
    *s = Stamp{true, damageable, nowMs, rez, useSerial_};
  }


  Player* Find(std::uint64_t peer) {
    for (Player& p : players_) {
      if (p.occupied && p.peer == peer) return &p;
    }
    return nullptr;
  }

  const Player* Find(std::uint64_t peer) const {
    for (const Player& p : players_) {
      if (p.occupied && p.peer == peer) return &p;
    }
    return nullptr;
  }

  // A slot for a new peer: a free one, else the one whose window ends first (the peer whose cover matters least).
  Player* Claim(std::uint64_t peer) {
    Player* slot = nullptr;
    for (Player& p : players_) {
      if (!p.occupied) {
        slot = &p;
        break;
      }
      if (slot == nullptr || p.endMs < slot->endMs) slot = &p;
    }
    *slot = Player{};
    slot->occupied = true;
    slot->peer = peer;
    return slot;
  }

  // The number of accepted uses so far, across all peers: the use a stamp was made in (Cat's g_last_use is one global value too).
  std::uint64_t useSerial_ = 0;
  std::array<Player, kMaxPeers> players_{};
};

// ---- POWER BOOST's cheat death, the boosted shooter's bonus, the self-damage cost and the client's outgoing bonus
//
// The pure rules of src/runtime/combat/powerboost.cpp (its header comment, and Hooked_Damage, WouldKill, Survivable,
// SelfDamageTick and Hooked_Send). A rule takes values: a damageable's Vitals, the times, and the window and amounts a binding
// loaded. The constants below are the shipped stock tuning; each names its source at its declaration.

// ability_properties.buff in src/core/combat_balance/balance_values.h, the values shipped_settings.h maps to PowerBoost.ini
// [buff] and [rez].
inline constexpr std::uint64_t kCheatDeathSeconds = 5;     // cheat_death_seconds (balance_values.h:68)
inline constexpr std::uint64_t kCheatDeathWindowMs = kCheatDeathSeconds * kMsPerSecond;
inline constexpr float kBodyBonusDamage = 1.0f;            // damage_bonus_body (balance_values.h:65)
inline constexpr float kHeadBonusDamage = 2.0f;            // damage_bonus_head (balance_values.h:66)
inline constexpr int kHeadBodyPart = 5;                    // head_body_part (balance_values.h:67)
inline constexpr float kSelfDamagePerTick = 5.0f;          // self_damage_per_tick (balance_values.h:72)
inline constexpr std::uint64_t kSelfDamageTickSeconds = 1; // self_damage_tick_seconds (balance_values.h:73, 1.0)
inline constexpr std::uint64_t kSelfDamageTickMs = kSelfDamageTickSeconds * kMsPerSecond;
inline constexpr bool kSelfDamageLethal = false;           // self_damage_lethal (balance_values.h:74)
// A survivable hit leaves at least this much health (powerboost.cpp Survivable: "the largest damage that leaves at least 1 health").
inline constexpr float kHealthFloor = 1.0f;

// A damageable's health state as the rule reads it: the shield and health it holds, and whether it is dead or its shield is down.
// The binding reads them from the damageable's record (powerboost.cpp WouldKill: the record's flag byte, its shield and health).
struct Vitals {
  float shield = 0;
  float health = 0;
  bool dead = false;
  bool shieldDown = false;
};

// Would `damage` kill? The shield takes the hit first; health sees the rest once the shield is down or the hit is at least twice
// the shield (powerboost.cpp WouldKill).
inline bool WouldKill(const Vitals& v, float damage) {
  if (v.dead || v.health <= 0) return false;
  const bool big = damage >= v.shield + v.shield;
  float toHealth = 0;
  bool reaches = false;
  if (v.shield > 0) {
    toHealth = big ? damage - v.shield : 0;
    reaches = v.shieldDown || big;
  } else {
    toHealth = damage;
    reaches = v.shieldDown;
  }
  return reaches && v.health - toHealth <= 0;
}

// The largest damage that leaves at least kHealthFloor health (powerboost.cpp Survivable).
inline float Survivable(const Vitals& v, float damage) {
  const float keep = v.health - kHealthFloor > 0 ? v.health - kHealthFloor : 0;
  const float most = (v.shield > 0 ? v.shield : 0) + keep;
  return damage < most ? damage : most;
}

// Cheat death holds for a linked teammate whose buff carries the rez, from the first link of the use, until firstLinkMs + windowMs
// (powerboost.cpp AddBuff's rez_until and Hooked_Damage's grace check). A link that broke has lost its rez buff, so it does not hold.
inline bool CheatDeathHolds(bool rezBuff, std::uint64_t nowMs, std::uint64_t firstLinkMs, std::uint64_t windowMs) {
  return rezBuff && nowMs < firstLinkMs + windowMs;
}

// The server's cheat death for a damageable, over every open window that links it (CheatDeathHolds with the link's rez and first time).
inline bool OverchargeRules::CheatDeathHoldsFor(std::uint32_t damageable, std::uint64_t nowMs) const {
  for (const Player& p : players_) {
    if (!Linked(p, damageable, nowMs)) continue;
    const Stamp* s = FindStamp(p, damageable);
    if (s != nullptr && CheatDeathHolds(s->rez, nowMs, s->firstMs, kCheatDeathWindowMs)) return true;
  }
  return false;
}

// The damage a hit deals while cheat death holds: a hit that would kill leaves the target at kHealthFloor health (Survivable); any
// other hit is unchanged (powerboost.cpp Hooked_Damage).
inline float CheatDeathDamage(const Vitals& v, float damage, bool cheatDeathHolds) {
  if (!cheatDeathHolds || !WouldKill(v, damage)) return damage;
  return Survivable(v, damage);
}

// The boosted shooter's bonus: a gun hit by a boosted shooter adds the body amount, or the head amount on the head part, before
// the target's own reduction and cheat death. Nothing is added to a hit of no damage, to a hit that is not from a gun, or from a
// shooter that is not boosted (powerboost.cpp Hooked_Damage).
inline float ShooterBonusDamage(float damage, bool boosted, bool gun, int bodyPart) {
  if (damage <= 0 || !boosted || !gun) return damage;
  return damage + (bodyPart == kHeadBodyPart ? kHeadBonusDamage : kBodyBonusDamage);
}

// The damage one self-cost tick takes from the user: the tick's amount, but never the last point of health unless the cost is lethal
// (then the tick is clamped by Survivable). A dead user takes none, so the cost ends with the use (powerboost.cpp SelfDamageTick).
inline float SelfCostDamage(const Vitals& v, float cost, bool lethal) {
  if (v.dead) return 0;
  if (!lethal && WouldKill(v, cost)) return Survivable(v, cost);
  return cost;
}

// A tick is due at nowMs while the cost runs: from nextMs, and before untilMs (powerboost.cpp SelfDamageTick).
inline bool SelfCostTickDue(std::uint64_t nowMs, std::uint64_t nextMs, std::uint64_t untilMs) {
  return nowMs >= nextMs && nowMs < untilMs;
}

// The tick after one taken at nowMs: tickMs after the last due time, and never a burst after a hitch (powerboost.cpp SelfDamageTick).
inline std::uint64_t NextSelfCostTickMs(std::uint64_t nowMs, std::uint64_t nextMs, std::uint64_t tickMs) {
  std::uint64_t next = nextMs + tickMs;
  if (next <= nowMs) next = nowMs + tickMs;
  return next;
}

// The bonus a boosted client's own outgoing hit gets. The port has none, and its starting value is the port's decision: 0 by
// construction, with no settings value that a later read could overwrite. powerboost.cpp starts g_damage_bonus at 0.25 (line 145)
// and only ReadIni zeroes it; when the cone's prologue checks fail ReadIni never runs, so a boosted hit is multiplied by 1.25
// (#2834). The rule takes no settings argument, so no read can set the bonus.
inline constexpr float kClientDamageBonus = 0.0f;

struct ClientBonus {
  float bonus = kClientDamageBonus;
};

// A boosted client's outgoing amount: multiplied by (1 + bonus) when boosted, and unchanged otherwise.
inline float ClientBoostedAmount(float amount, bool boosted, const ClientBonus& client) {
  if (!boosted) return amount;
  return amount * (1.0f + client.bonus);
}

}  // namespace nevr_combat::overcharge
