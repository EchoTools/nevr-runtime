#pragma once

// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): the use, link and unlink markers that
// EchoCombat sends as DamageDealt are these three messages here.
// The OVERCHARGE messages' sender and listener (docs/adr/0050-combat-message-schema.md sections 3 to 5, 7 and 8), written against the
// combat core's port (combat/combat_host.h), so the one implementation runs on the PC edge, on the Quest's later and on the fake.
//
// Three requests travel from a client to its server (ADR section 4, rows 13 to 15):
//   - nevr_combat_overcharge_use: the client's player used POWER BOOST. Sent once per use, to the authority peer.
//   - nevr_combat_overcharge_link / nevr_combat_overcharge_unlink: a teammate entered or left the client's cone. Sent when a
//     target's linked state flips.
// The codec of the bodies and the rule the server applies to them are overcharge_rules.h (Use, Link, Unlink of OverchargeRules); this
// header adds the two halves that carry them: the sender (a client encodes a body and sends it to its authority peer) and the
// listener (a server decodes a body, hands it to the rule and writes the record). The server decides from its own table: no field
// of a message sets a reduction (overcharge_rules.h, DamageReductionPermille), and the listener forwards no body bytes.
//
// Roles. The three types are client-to-server requests. A server's listener takes them. A client registers the same three types, so no
// plugin can take one (ADR section 1, kDuplicateType), and refuses what reaches them as `not_for_client` (ADR section 4); a server
// sends none (a send on a server answers kNotOffered, as AuthorityPeer does).
//
// Rate. The host bounds these types per (peer, type) before the listener (ADR section 7): a listen by the combat owner registers
// each with its bound (compat/peer_dispatch_rules.h ListenRate; 10 per 10 s for the use, 1280 per 10 s for a link and for an
// unlink). The listener adds no second count; it bounds only its own refusal lines.
//
// Records, under [NEVR.COMBAT] (the edge adds the tag and the role; a record never carries a body, only its validated fields; ADR
// section 8; docs/quest/combat/overcharge.md):
//   Info    `overcharge_use accepted`   kind peer damageable dr_permille seconds rez   (once per use; at most 10 per peer in 10 s, the host's bound)
//   Debug   `overcharge_link accepted`, `overcharge_unlink accepted`   kind peer damageable links   (per target: Debug, not Info)
//   Warning `message refused`   kind peer bytes reason suppressed   (at most kRefusalLinesPerWindow in kRefusalWindowMs)
//   Warning `message not sent`  kind peer bytes reason suppressed   (a send the port answered with a final status)
//
// Inert. Nothing installs a Messages object until the OVERCHARGE cutover; runtime/combat/combat_edge.h InstallOvercharge is the one
// registration call, and it registers nothing while the combat.overcharge switch is off.
//
// Platform-free: the standard library, nlohmann::json (through overcharge_rules.h) and the port.

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/overcharge/overcharge_rules.h"

namespace nevr_combat::overcharge {

enum class Role : std::uint8_t { kServer, kClient };

// ---- the log vocabulary (ADR section 8; `kind` is the message's name without `nevr_combat_`)

inline constexpr std::string_view kKindUse = "overcharge_use";
inline constexpr std::string_view kKindLink = "overcharge_link";
inline constexpr std::string_view kKindUnlink = "overcharge_unlink";

inline constexpr std::string_view kEventUseAccepted = "overcharge_use accepted";
inline constexpr std::string_view kEventLinkAccepted = "overcharge_link accepted";
inline constexpr std::string_view kEventUnlinkAccepted = "overcharge_unlink accepted";
inline constexpr std::string_view kEventRefused = "message refused";
inline constexpr std::string_view kEventNotSent = "message not sent";

// ADR section 3: a client-to-server type received by a client. The codec's Refusal has no member for it (a body is never read), so the
// token is the listener's own.
inline constexpr std::string_view kReasonNotForClient = "not_for_client";

// ADR section 8: one Warning per refusal, at most 10 in 10 s, the rest counted in the next one's `suppressed`.
inline constexpr std::uint32_t kRefusalLinesPerWindow = 10;
inline constexpr std::uint64_t kRefusalWindowMs = 10000;

/// The port's status as a word, for a `reason` field.
inline std::string_view StatusName(HostStatus status) {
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

/// The refusal bound of ADR section 8: at most kRefusalLinesPerWindow lines in each kRefusalWindowMs window; the lines a window does
/// not write are counted and the next written line carries the count.
class RefusalLimiter {
 public:
  /// True when this line is written now; `*suppressed` is then the count of lines not written since the last written one.
  bool Take(std::uint64_t nowMs, std::uint64_t* suppressed) noexcept {
    if (!started_ || nowMs - windowStartMs_ >= kRefusalWindowMs) {
      started_ = true;
      windowStartMs_ = nowMs;
      written_ = 0;
    }
    if (written_ >= kRefusalLinesPerWindow) {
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

/// What a Send* call answers: the codec's refusal when the value was refused before anything was sent (the value is out of its bound),
/// and the port's status of the send (or of the authority peer's lookup). `Ok()` only when the host took the message.
struct Sent {
  Refusal refusal = Refusal::kNone;
  HostStatus status = HostStatus::kOk;
  bool Ok() const noexcept { return refusal == Refusal::kNone && status == HostStatus::kOk; }
};

/// What Install answers: the port's status of each registration.
struct Installed {
  HostStatus use = HostStatus::kOk;
  HostStatus link = HostStatus::kOk;
  HostStatus unlink = HostStatus::kOk;
  bool Ok() const noexcept {
    return use == HostStatus::kOk && link == HostStatus::kOk && unlink == HostStatus::kOk;
  }
};

/// What the cutover does with the OVERCHARGE rules this frame, from the edge's answer to the registration (runtime/combat/
/// overcharge_cutover in combat.cpp). A refusal the edge reports for good wins over a registration: the rules are then never wired.
enum class WireStep { kWait, kWire, kRefuse };
constexpr WireStep WireStepFor(bool registered, bool refused) noexcept {
  if (refused) return WireStep::kRefuse;
  return registered ? WireStep::kWire : WireStep::kWait;
}

/// The longest a use may wait for the authority before it is dropped, in milliseconds. A use the server takes later than this starts its
/// boost late and for the wrong span, so it is dropped with a log line instead (runtime/combat/combat.cpp, SendHeldUse).
inline constexpr std::uint64_t kHeldUseMaxMs = 10000;

/// One OVERCHARGE use held for the game loop to send (runtime/combat/combat.cpp, SendHeldUse). The heal route can run on any thread, so it
/// holds the use here and the frame sends it. A send the authority is not ready for keeps the use held for a later frame, up to kHeldUseMaxMs.
enum class PendingOutcome { kNone, kSent, kWaiting, kExpired };
class PendingUse {
 public:
  /// Holds `use`, made at `nowMs`, which replaces a use still held. Returns true when one was held and is now replaced.
  bool Hold(const OverchargeUse& use, std::uint64_t nowMs) noexcept {
    if (refused_) return false;  // after a refusal no use is held: the caller logs the drop (Refused)
    const bool replaced = held_;
    use_ = use;
    heldAtMs_ = nowMs;
    held_ = true;
    return replaced;
  }
  bool Held() const noexcept { return held_; }
  /// Releases the held use without sending it. Returns true when one was held.
  bool Discard() noexcept {
    const bool was = held_;
    held_ = false;
    return was;
  }
  /// The use path closes for good: the authority refused the message type, or the edge was released. No use is held from now on, and a use
  /// held now is released. Returns true when one was held.
  bool Refuse() noexcept {
    const bool was = held_;
    held_ = false;
    refused_ = true;
    return was;
  }
  bool Refused() const noexcept { return refused_; }
  /// Offers the held use to `send` at `nowMs`. A use held longer than kHeldUseMaxMs is released without an offer (kExpired). Otherwise
  /// `send` returns true when it took the use and false when the authority is not ready for it yet: a taken use is released (kSent), and a
  /// use the authority is not ready for stays held and is offered again (kWaiting).
  template <class Send>
  PendingOutcome Offer(std::uint64_t nowMs, Send&& send) {
    if (!held_) return PendingOutcome::kNone;
    if (nowMs > heldAtMs_ && nowMs - heldAtMs_ > kHeldUseMaxMs) {
      held_ = false;
      return PendingOutcome::kExpired;
    }
    if (!send(use_)) return PendingOutcome::kWaiting;
    held_ = false;
    return PendingOutcome::kSent;
  }

 private:
  OverchargeUse use_{};
  std::uint64_t heldAtMs_ = 0;
  bool held_ = false;
  bool refused_ = false;
};

/// The sender and the listener of the three OVERCHARGE requests over one edge. The edge keeps the address of this object as each
/// listener's user pointer until the listeners are removed, so the object outlives them and is neither copied nor moved. Every call is
/// made on the game thread, as the port requires.
template <CombatHost H>
class Messages {
 public:
  Messages(H& host, Role role) noexcept : host_(host), role_(role) {}
  Messages(const Messages&) = delete;
  Messages& operator=(const Messages&) = delete;

  /// Registers the listener of each of the three types, in both roles. Each status is the port's, so a type another owner holds is
  /// kDuplicateType and one the broadcaster cannot take yet is kNotReady (the edge retries it each frame).
  Installed Install() noexcept {
    Installed result;
    result.use = host_.Listen(kOverchargeUseType, &Messages::OnUse, this);
    result.link = host_.Listen(kOverchargeLinkType, &Messages::OnLink, this);
    result.unlink = host_.Listen(kOverchargeUnlinkType, &Messages::OnUnlink, this);
    return result;
  }

  // ---- the sender (a client)

  Sent SendUse(const OverchargeUse& m) noexcept { return Send(kOverchargeUseType, kKindUse, EncodeOverchargeUse(m), ValidateUse(m)); }
  Sent SendLink(const OverchargeLink& m) noexcept {
    return Send(kOverchargeLinkType, kKindLink, EncodeOverchargeLink(m), ValidateLink(m));
  }
  Sent SendUnlink(const OverchargeUnlink& m) noexcept {
    return Send(kOverchargeUnlinkType, kKindUnlink, EncodeOverchargeUnlink(m), ValidateUnlink(m));
  }

  // ---- the server's rule

  /// Ends the windows whose time has come (OverchargeRules::Tick). The edge calls it once per frame once the cutover wires it.
  void Tick() noexcept { rules_.Tick(host_.NowMs()); }

  const OverchargeRules& Rules() const noexcept { return rules_; }
  /// The same rules, writable: the process-damage pass-through reads them through a pointer the cutover sets (combat.cpp, overcharge_cutover).
  OverchargeRules& Rules() noexcept { return rules_; }

 private:
  static void OnUse(void* self, std::uint64_t sender, std::uint64_t, Bytes body) { static_cast<Messages*>(self)->TakeUse(sender, body); }
  static void OnLink(void* self, std::uint64_t sender, std::uint64_t, Bytes body) { static_cast<Messages*>(self)->TakeLink(sender, body); }
  static void OnUnlink(void* self, std::uint64_t sender, std::uint64_t, Bytes body) {
    static_cast<Messages*>(self)->TakeUnlink(sender, body);
  }

  static std::string_view Text(Bytes body) noexcept {
    return std::string_view(reinterpret_cast<const char*>(body.data()), body.size());
  }

  // What the encoder's refusal was: the encoders answer an empty string for a refused value, and the validators name the token.
  static Refusal ValidateUse(const OverchargeUse& m) noexcept { return detail::ValidateUse(m); }
  static Refusal ValidateLink(const OverchargeLink& m) noexcept { return detail::ValidateLink(m); }
  static Refusal ValidateUnlink(const OverchargeUnlink& m) noexcept {
    return detail::CheckUnsigned(m.damageable, kMinDamageable, kMaxDamageable);
  }

  Sent Send(std::uint64_t type, std::string_view kind, const std::string& body, Refusal refused) noexcept {
    Sent out;
    if (refused != Refusal::kNone) {
      out.refusal = refused;
      WriteNotSent(kind, 0, body.size(), RefusalName(refused));
      return out;
    }
    if (role_ == Role::kServer) {
      out.status = HostStatus::kNotOffered;
      WriteNotSent(kind, 0, body.size(), StatusName(out.status));
      return out;
    }
    const PeerResult authority = host_.AuthorityPeer();
    if (authority.status != HostStatus::kOk) {
      out.status = authority.status;
      // kNotReady is a wait, not a failure: the caller tries again on a later frame (nevr-combat-message section 5).
      if (authority.status != HostStatus::kNotReady) WriteNotSent(kind, 0, body.size(), StatusName(authority.status));
      return out;
    }
    const Bytes bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
    out.status = host_.Send(authority.peer, type, bytes);
    if (out.status != HostStatus::kOk && out.status != HostStatus::kNotReady) {
      WriteNotSent(kind, authority.peer, body.size(), StatusName(out.status));
    }
    return out;
  }

  void TakeUse(std::uint64_t sender, Bytes body) noexcept {
    if (role_ == Role::kClient) return WriteRefused(kKindUse, sender, body.size(), kReasonNotForClient);
    const Parsed<OverchargeUse> parsed = DecodeOverchargeUse(Text(body));
    if (parsed.refusal != Refusal::kNone) return WriteRefused(kKindUse, sender, body.size(), RefusalName(parsed.refusal));
    const Refusal refused = rules_.Use(sender, parsed.value, host_.NowMs());
    if (refused != Refusal::kNone) return WriteRefused(kKindUse, sender, body.size(), RefusalName(refused));
    const std::string peer = std::to_string(sender);
    const std::string damageable = std::to_string(parsed.value.damageable);
    const std::string permille = std::to_string(parsed.value.drPermille);
    const std::string seconds = std::to_string(parsed.value.seconds);
    Write(LogLevel::kInfo, kEventUseAccepted,
          {{"kind", kKindUse},
           {"peer", peer},
           {"damageable", damageable},
           {"dr_permille", permille},
           {"seconds", seconds},
           {"rez", parsed.value.rez ? "true" : "false"}});
  }

  void TakeLink(std::uint64_t sender, Bytes body) noexcept {
    if (role_ == Role::kClient) return WriteRefused(kKindLink, sender, body.size(), kReasonNotForClient);
    const Parsed<OverchargeLink> parsed = DecodeOverchargeLink(Text(body));
    if (parsed.refusal != Refusal::kNone) return WriteRefused(kKindLink, sender, body.size(), RefusalName(parsed.refusal));
    const std::uint64_t now = host_.NowMs();
    const Refusal refused = rules_.Link(sender, parsed.value.damageable, parsed.value.rez, now);
    if (refused != Refusal::kNone) return WriteRefused(kKindLink, sender, body.size(), RefusalName(refused));
    WriteTarget(kEventLinkAccepted, kKindLink, sender, parsed.value.damageable, now);
  }

  void TakeUnlink(std::uint64_t sender, Bytes body) noexcept {
    if (role_ == Role::kClient) return WriteRefused(kKindUnlink, sender, body.size(), kReasonNotForClient);
    const Parsed<OverchargeUnlink> parsed = DecodeOverchargeUnlink(Text(body));
    if (parsed.refusal != Refusal::kNone) return WriteRefused(kKindUnlink, sender, body.size(), RefusalName(parsed.refusal));
    rules_.Unlink(sender, parsed.value.damageable);
    WriteTarget(kEventUnlinkAccepted, kKindUnlink, sender, parsed.value.damageable, host_.NowMs());
  }

  void WriteTarget(std::string_view event, std::string_view kind, std::uint64_t sender, std::uint32_t damageable,
                   std::uint64_t nowMs) noexcept {
    const std::string peer = std::to_string(sender);
    const std::string target = std::to_string(damageable);
    const std::string links = std::to_string(rules_.LinkCount(sender, nowMs));
    Write(LogLevel::kDebug, event, {{"kind", kind}, {"peer", peer}, {"damageable", target}, {"links", links}});
  }

  void WriteRefused(std::string_view kind, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) noexcept {
    WriteBounded(kEventRefused, kind, peer, bytes, reason);
  }
  void WriteNotSent(std::string_view kind, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) noexcept {
    WriteBounded(kEventNotSent, kind, peer, bytes, reason);
  }

  void WriteBounded(std::string_view event, std::string_view kind, std::uint64_t peer, std::uint64_t bytes,
                    std::string_view reason) noexcept {
    std::uint64_t suppressed = 0;
    if (!limiter_.Take(host_.NowMs(), &suppressed)) return;
    const std::string peerText = std::to_string(peer);
    const std::string bytesText = std::to_string(bytes);
    const std::string suppressedText = std::to_string(suppressed);
    Write(LogLevel::kWarning, event,
          {{"kind", kind}, {"peer", peerText}, {"bytes", bytesText}, {"reason", reason}, {"suppressed", suppressedText}});
  }

  void Write(LogLevel level, std::string_view event, std::initializer_list<LogField> fields) noexcept {
    host_.Log(LogRecord{level, event, std::span<const LogField>(fields.begin(), fields.size())});
  }

  H& host_;
  Role role_;
  OverchargeRules rules_;
  RefusalLimiter limiter_;
};

}  // namespace nevr_combat::overcharge
