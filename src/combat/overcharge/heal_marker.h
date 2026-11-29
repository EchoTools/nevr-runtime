#pragma once
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54).
// POWER BOOST's heal markers on a client: what a HealServer call that carries a marker does, the client's record of its own use, and
// the count of declined markers. This is EchoCombat's Hooked_Heal (plugin/powerboost.cpp, the marker branch) and its client half of a
// use, ported onto the OVERCHARGE message layer (overcharge.h, Messages::SendUse): the use reaches the server as an OVERCHARGE use
// message, not as a DamageDealt that carries the marker. The decode is runtime/patch/powerboost_rules.h, which the PC and the Quest
// share (#2339); this header decides and records. It calls nothing of the game's and writes no log line: the binding applies the
// decision, calls the send, and writes the lines the report names.
//
// The order is EC's (Hooked_Heal): an unlink band first; then the rez flag; a declined amount (malformed) is counted; a use is recorded
// and sent on the client; a link does nothing on the client (its marker is the link message the cone sends, cone_edge.h); anything
// else is a heal, and the heal body runs (the binding's detour calls it). On the server a marker is never a heal and acts on
// nothing here: the server takes the same use, link and unlink from the OVERCHARGE messages (Messages::TakeUse, TakeLink,
// TakeUnlink), which is where such a marker reaches it in this port. Declined markers are counted on both roles.
//
// The caller serialises the calls. EC kept atomics because its decline lines could run on two threads; this port's binding takes one lock.
#include <cstdint>
#include <optional>

#include "combat/overcharge/overcharge_rules.h"
#include "runtime/patch/powerboost_rules.h"

namespace nevr_combat::overcharge {

// The index a heal carries is 16 bits (EC's `index & 0xffff`); the damageable is that index.
inline constexpr std::uint32_t kDamageableMask = 0xffffu;

// ---- the route of a heal amount

enum class HealRoute : std::uint8_t {
  kHeal,        // not a marker: the heal body runs
  kClientUse,   // the client's own use: record it (ClientUse) and send it to the server (SendUse)
  kSwallow,     // a marker that does nothing here: never a heal
  kDeclined,    // a malformed use or link: never a heal, counted (DeclinedCount)
};

struct HealDecision {
  HealRoute route = HealRoute::kHeal;
  OverchargeUse use{};   // kClientUse only
  bool rez = false;      // kDeclined only: the rez flag the declined marker carried
};

// The route of a heal amount that HealServer received for `damageable`, on the server or on a client.
inline HealDecision DecideHeal(float amount, std::uint32_t damageable, bool server) {
  const nevr_powerboost::Marker m = nevr_powerboost::Decode(amount);
  switch (m.kind) {
    case nevr_powerboost::kUnlink:
      return HealDecision{HealRoute::kSwallow, {}, false};
    case nevr_powerboost::kDeclined:
      return HealDecision{HealRoute::kDeclined, {}, m.rez != 0};
    case nevr_powerboost::kUse:
      if (server) return HealDecision{HealRoute::kSwallow, {}, false};
      return HealDecision{HealRoute::kClientUse, OverchargeUse{damageable, m.drPermille, m.seconds, m.rez != 0}, false};
    case nevr_powerboost::kLink:
      return HealDecision{HealRoute::kSwallow, {}, false};
    default:
      return HealDecision{HealRoute::kHeal, {}, false};
  }
}

// ---- this client's own use (EC's g_used_at, g_self_index, g_boosted_until and g_dr_*)

struct ClientUse {
  nevr_powerboost::UseState use{0, 0, 0, false};   // usedAt 0: this client has used nothing; read by LinkMarker
  std::uintptr_t dcs = 0;                          // the damageable system the use was made in (EC's g_self_cs)
  std::uint32_t damageable = 0;                    // the user's own damageable: the damage boost is for it
  std::uint64_t boostedUntilMs = 0;                // the client's damage boost runs to here (EC's g_boosted_until)
};

// The client's use at nowMs in the damageable system dcs: the use state a link marker reads, the damageable it names, and the
// boost's end.
inline void RecordClientUse(ClientUse& s, const OverchargeUse& use, std::uint64_t nowMs, std::uintptr_t dcs) {
  s.use = nevr_powerboost::UseState{nowMs, use.drPermille, use.seconds, use.rez};
  s.dcs = dcs;
  s.damageable = use.damageable;
  s.boostedUntilMs = nowMs + static_cast<std::uint64_t>(use.seconds) * kMsPerSecond;
}

// ---- the declined markers: how many there have been, and which line each decline writes (EC's Hooked_Heal and FlushDeclined)

inline constexpr std::uint32_t kDeclinedEachLines = 32;                // the first declines, each with its own line
inline constexpr std::uint32_t kDeclinedFirstRest = kDeclinedEachLines + 1;  // the line that says the later ones are counted, not logged
inline constexpr std::uint64_t kDeclinedQuietSeconds = 10;             // no decline this long writes the count; summaries are this far apart
inline constexpr std::uint64_t kDeclinedQuietMs = kDeclinedQuietSeconds * kMsPerSecond;

enum class DeclinedLine : std::uint8_t {
  kNone,       // counted, not written
  kEach,       // one of the first kDeclinedEachLines: "marker ... declined"
  kFirstRest,  // the line after the first kDeclinedEachLines: the later declines are counted, not logged
  kSummary,    // the count, at most once per kDeclinedQuietMs after kFirstRest
};

struct DeclinedReport {
  DeclinedLine line = DeclinedLine::kNone;
  std::uint32_t count = 0;   // the declines so far, this one included
  bool first = false;        // the first decline this process has counted (EC logs the thread it ran on, once)
};

class DeclinedCount {
 public:
  // A decline at nowMs. Each of the first kDeclinedEachLines is written; the next writes kFirstRest; after it a summary is written
  // at most once per kDeclinedQuietMs.
  DeclinedReport Decline(std::uint64_t nowMs) {
    DeclinedReport report;
    report.first = count_ == 0;
    declinedAtMs_ = nowMs;
    ++count_;
    report.count = count_;
    if (count_ <= kDeclinedEachLines) {
      report.line = DeclinedLine::kEach;
    } else if (count_ == kDeclinedFirstRest) {
      lineAtMs_ = nowMs;
      report.line = DeclinedLine::kFirstRest;
    } else if (nowMs - lineAtMs_ >= kDeclinedQuietMs) {
      lineAtMs_ = nowMs;
      report.line = DeclinedLine::kSummary;
    }
    if (report.line != DeclinedLine::kNone && count_ > writtenCount_) writtenCount_ = count_;
    return report;
  }

  // EC's FlushDeclined: the count the last written line did not cover, once no decline has come for kDeclinedQuietMs.
  std::optional<std::uint32_t> Flush(std::uint64_t nowMs) {
    if (count_ <= writtenCount_ || nowMs - declinedAtMs_ < kDeclinedQuietMs) return std::nullopt;
    writtenCount_ = count_;
    return count_;
  }

  std::uint32_t Count() const { return count_; }

 private:
  std::uint32_t count_ = 0;
  std::uint32_t writtenCount_ = 0;   // the count the last written line covered
  std::uint64_t declinedAtMs_ = 0;   // the last decline's time
  std::uint64_t lineAtMs_ = 0;       // the time of the last kFirstRest or kSummary line
};

}  // namespace nevr_combat::overcharge
