// drone_killed.h: the sender and the listener of the drone_killed message (nevr_combat_drone_killed,
// docs/adr/0050-combat-message-schema.md section 4 row 6) over one combat edge (combat/combat_host.h).
//
// The server announces each drone whose health ran out: one message to every peer of its match, sent once (ADR 0050 section 1),
// with the server's own kill count as the message's id. The game event behind Killed is CR15NetDamageableCS's death announcement,
// echovr.exe 0x140ccf3a0 (ReVault project echovr, reconstruction node 100895252, claude-sonnet-5-5, grade H; the facts and their
// check are in drone_killed_rules.h, namespace game): the low 16 bits of its handle argument (the slot number; drone_kill_targets.h calls the argument `slot`) are Killed's
// `drone`. A client takes it only from its authority peer and applies each kill
// number once (KillLedger, drone_killed_rules.h): the apply function it was given shuts the drone down there. A server that
// receives the message refuses it (not_for_server) without reading the body; a client never sends it (not_offered).
//
// Records (ADR 0050 section 8, [NEVR.COMBAT] through the edge's Log, each with kind, role, peer and bytes): `drone_killed announced`
// (Info, a server's send the edge took, with the kill and the drone), `drone_killed applied` (Info, a client's first take of a kill
// number from its current authority, with the kill and the drone), `drone_killed duplicate` (Debug, a kill number already applied), and the bounded Warnings `message refused`, `message not sent` and
// `drone_killed not applied` (the drone observers could not shut the drone down), each with `reason`; the refusal bound is
// overcharge.h's RefusalLimiter, one implementation for every combat message. The edge itself writes `drone_killed sent` and
// `drone_killed received` with the peer and the size.
//
// Pure C++, header only, as the rules header it uses: it names no platform and no game address. The edge passes the peer that
// means "every peer of the match" (on PC EchoVR::Peer_AllPeers, src/abi/echovr.h), since the combat core takes no ABI header.
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/drone/drone_killed_rules.h"
#include "combat/overcharge/overcharge.h"

namespace nevr_drone_killed {

// ---- the log vocabulary (ADR 0050 section 8; `kind` is the message's name without `nevr_combat_`)

inline constexpr std::string_view kKind = "drone_killed";
inline constexpr std::string_view kEventAnnounced = "drone_killed announced";
inline constexpr std::string_view kEventApplied = "drone_killed applied";
inline constexpr std::string_view kEventDuplicate = "drone_killed duplicate";
inline constexpr std::string_view kEventNotApplied = "drone_killed not applied";
inline constexpr std::string_view kEventRefused = "message refused";
inline constexpr std::string_view kEventNotSent = "message not sent";

// The reason a kill from the authority was not applied: the drone observers are not installed, so the drone stays shown here.
inline constexpr std::string_view kReasonObserversOff = "drone_observers_not_installed";

// The most kills a server holds before it can announce them (KillQueue). A wire-format value (AGENTS.md "Limit source"): a kill
// number is 16 bits (ADR 0050 section 5, kMaxValue), so a batch of more than kMaxValue + 1 kills would repeat a kill number within
// one drain, and a client's ledger would drop the repeat as a duplicate. A kill past the bound is dropped and counted.
inline constexpr std::size_t kMaxPendingKills = static_cast<std::size_t>(kMaxValue) + 1;

/// The kills a server's death hook queued for the frame to announce: at most kMaxPendingKills at once, the rest dropped and counted.
/// Not thread-safe: the edge holds it under its own lock.
class KillQueue {
 public:
  /// Queues `drone`. False when the queue is full: the kill is dropped and counted.
  bool Push(std::uint32_t drone) {
    if (drones_.size() >= kMaxPendingKills) {
      ++dropped_;
      return false;
    }
    drones_.push_back(drone);
    return true;
  }
  /// The queued kills, in order; the queue is empty after.
  std::vector<std::uint32_t> Take() {
    std::vector<std::uint32_t> out;
    out.swap(drones_);
    return out;
  }
  /// The kills dropped since the last call; the count is zero after.
  std::uint64_t TakeDropped() {
    const std::uint64_t n = dropped_;
    dropped_ = 0;
    return n;
  }
  /// Empties the queue and the count.
  void Clear() {
    drones_.clear();
    dropped_ = 0;
  }

 private:
  std::vector<std::uint32_t> drones_;
  std::uint64_t dropped_ = 0;
};

/// The sender and the listener over one edge. The edge keeps the address of this object as the listener's user pointer until the
/// listeners are removed, so the object outlives them and is neither copied nor moved. Every call is made on the game thread.
template <nevr_combat::CombatHost H>
class Messages {
 public:
  /// Shuts the drone whose damageable index is `drone` down here. True when it did; false when it could not (no observers).
  using ApplyFn = bool (*)(std::uint32_t drone) noexcept;

  /// `allPeers` is the peer a server sends to so that every peer of its match receives the message. `apply` may be null: a kill
  /// then is never applied, and each one writes `drone_killed not applied`.
  Messages(H& host, Role role, std::uint64_t allPeers, ApplyFn apply) noexcept
      : host_(host), role_(role), allPeers_(allPeers), apply_(apply) {}
  Messages(const Messages&) = delete;
  Messages& operator=(const Messages&) = delete;

  /// Registers the listener, in both roles (a server's listener refuses what it takes). The status is the port's.
  nevr_combat::HostStatus Install() noexcept { return host_.Listen(nevr_combat::kDroneKilledType, &Messages::OnMessage, this); }

  /// A server's drone whose damageable index is `drone` was killed: the kill count goes up by one and its low 16 bits are the
  /// message's `kill`; `drone` is sent as its low 16 bits. A client sends nothing (kNotOffered). The status is the port's.
  nevr_combat::HostStatus Killed(std::uint32_t drone) noexcept {
    if (role_ == Role::kServer) {
      ++kills_;
      const std::uint32_t kill = kills_ & kMaxValue;
      const std::uint32_t index = drone & kMaxValue;
      const nevr_combat::HostStatus status = SendDroneKilled(host_, allPeers_, kill, index);
      if (status == nevr_combat::HostStatus::kOk) {
        const std::string peerText = std::to_string(allPeers_);
        const std::string killText = std::to_string(kill);
        const std::string droneText = std::to_string(index);
        const std::string bytesText = std::to_string(EncodeDroneKilled(kill, index).size());
        Write(nevr_combat::LogLevel::kInfo, kEventAnnounced,
              {{"kind", kKind}, {"peer", peerText}, {"bytes", bytesText}, {"kill", killText}, {"drone", droneText}});
      } else {
        WriteBounded(kEventNotSent, allPeers_, 0, nevr_combat::overcharge::StatusName(status));
      }
      return status;
    }
    WriteBounded(kEventNotSent, 0, 0, nevr_combat::overcharge::StatusName(nevr_combat::HostStatus::kNotOffered));
    return nevr_combat::HostStatus::kNotOffered;
  }

  /// Once per frame on the game thread. On a client it reads the authority peer and hands it to the ledger, which forgets its kill
  /// numbers when the authority changes or is gone (KillLedger::SeeAuthority): a new server counts its kills from 1 again.
  void Tick() noexcept {
    if (role_ != Role::kClient) return;
    const nevr_combat::PeerResult authority = host_.AuthorityPeer();
    ledger_.SeeAuthority(authority.status == nevr_combat::HostStatus::kOk ? std::optional<std::uint64_t>(authority.peer)
                                                                          : std::nullopt);
  }

  /// The kills a server has announced or tried to announce (its count, before the 16-bit cut).
  std::uint32_t Kills() const noexcept { return kills_; }

 private:
  static void OnMessage(void* self, std::uint64_t sender, std::uint64_t, nevr_combat::Bytes body) {
    static_cast<Messages*>(self)->Take(sender, body);
  }

  void Take(std::uint64_t sender, nevr_combat::Bytes body) noexcept {
    if (role_ == Role::kServer) return WriteBounded(kEventRefused, sender, body.size(), RefusalName(Refusal::kNotForServer));
    const DroneKilledDecoded decoded =
        DecodeDroneKilled(std::string_view(reinterpret_cast<const char*>(body.data()), body.size()));
    if (decoded.refusal != Refusal::kNone) return WriteBounded(kEventRefused, sender, body.size(), RefusalName(decoded.refusal));
    const nevr_combat::PeerResult authority = host_.AuthorityPeer();
    const std::optional<std::uint64_t> server =
        authority.status == nevr_combat::HostStatus::kOk ? std::optional<std::uint64_t>(authority.peer) : std::nullopt;
    const Decision decision = ledger_.Decide(role_, sender, server, decoded.message);
    const std::string peerText = std::to_string(sender);
    const std::string killText = std::to_string(decision.message.kill);
    const std::string droneText = std::to_string(decision.message.drone);
    const std::string bytesText = std::to_string(body.size());
    switch (decision.outcome) {
      case Decision::Outcome::kRefused:
        return WriteBounded(kEventRefused, sender, body.size(), RefusalName(decision.refusal));
      case Decision::Outcome::kDuplicate:
        return Write(nevr_combat::LogLevel::kDebug, kEventDuplicate,
                     {{"kind", kKind}, {"peer", peerText}, {"bytes", bytesText}, {"kill", killText}});
      case Decision::Outcome::kApplied:
        break;
    }
    if (apply_ == nullptr || !apply_(decision.message.drone)) {
      return WriteBounded(kEventNotApplied, sender, body.size(), kReasonObserversOff);
    }
    Write(nevr_combat::LogLevel::kInfo, kEventApplied,
          {{"kind", kKind}, {"peer", peerText}, {"bytes", bytesText}, {"kill", killText}, {"drone", droneText}});
  }

  void WriteBounded(std::string_view event, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) noexcept {
    std::uint64_t suppressed = 0;
    if (!limiter_.Take(host_.NowMs(), &suppressed)) return;
    const std::string peerText = std::to_string(peer);
    const std::string bytesText = std::to_string(bytes);
    const std::string suppressedText = std::to_string(suppressed);
    Write(nevr_combat::LogLevel::kWarning, event,
          {{"kind", kKind}, {"peer", peerText}, {"bytes", bytesText}, {"reason", reason}, {"suppressed", suppressedText}});
  }

  void Write(nevr_combat::LogLevel level, std::string_view event, std::initializer_list<nevr_combat::LogField> fields) noexcept {
    host_.Log(nevr_combat::LogRecord{level, event, std::span<const nevr_combat::LogField>(fields.begin(), fields.size())});
  }

  H& host_;
  Role role_;
  std::uint64_t allPeers_;
  ApplyFn apply_;
  std::uint32_t kills_ = 0;
  KillLedger ledger_;
  nevr_combat::overcharge::RefusalLimiter limiter_;
};

}  // namespace nevr_drone_killed
