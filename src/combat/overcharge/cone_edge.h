#pragma once
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54).
// POWER BOOST's cone on a client: the link decision for one target of a heal bubble, and the message a change sends. This is
// EchoCombat's ConeFilter and its client half of LinkState, ported onto the OVERCHARGE message layer (overcharge.h: a link is
// Messages::SendLink, an unlink is Messages::SendUnlink). The angle, the bands, the decision (ConeDecide with its bubble table),
// the link marker's seconds and the owner's distance are runtime/patch/powerboost_rules.h, which the PC and the Quest share
// (#2339); this header keeps the table, the owner's tests and the boost of this client's own damageable, and names the message.
// It reads no memory and calls nothing of the game's. The binding reads the bubble's radius and the owner's pose (EC's offsets:
// position at +0x8F8, orientation at +0xBD0), calls Check, and sends what Check names.
//
// The shipped form. The aim is the owner's head: EC's [cone] aim defaults to head, and aim=gun is not ported (the shipped build
// does not set it). The axis is the ini's [cone] axis, default +z, which the binding passes in. A bubble whose radius names no
// POWER BOOST cone is left to the game (ok, no message); so is MEDIGUN's band, since MEDIGUN is cut.
// The owner is never linked: a target whose squared distance from the head is below kOwnerHeadSquared, or whose distance from the
// aim origin is below kOwnerMinDist, is refused (EC's two tests). A refused target is out of range (ok false), and sends nothing.
//
// The server half. EC's LinkState buffs or unbuffs the target on the server (AddBuff, EndBuff); in this port that is the listeners
// of the link and unlink messages (overcharge.h TakeLink, TakeUnlink), so Check returns the message only.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "combat/overcharge/heal_marker.h"
#include "combat/overcharge/overcharge_rules.h"
#include "runtime/patch/powerboost_rules.h"

namespace nevr_combat::overcharge {

// EC's owner test on the head: the squared distance below 0.09 (that is 0.3 m squared, written as EC writes it).
inline constexpr float kOwnerHeadSquared = 0.09f;
inline constexpr std::size_t kVec3 = 3;
inline constexpr std::size_t kQuat = 4;
inline constexpr std::size_t kZ = 2;  // the z component of a vector

struct ConeInput {
  std::uintptr_t bubble = 0;        // the bubble's record: the table's key
  float radius = 0.0f;              // the bubble's radius (whole metres + angle / 100000; see ConeAngle)
  float head[kVec3] = {0.0f, 0.0f, 0.0f};          // the owner's position (+0x8F8)
  float orient[kQuat] = {0.0f, 0.0f, 0.0f, 1.0f};  // the owner's orientation, x y z w (+0xBD0)
  float axis[kVec3] = {0.0f, 0.0f, 1.0f};          // the aim axis in the owner's space (the ini's [cone] axis; default +z)
  float target[kVec3] = {0.0f, 0.0f, 0.0f};        // the target's position
  std::uintptr_t dcs = 0;           // the target's damageable system: the table's key, and this client's when it is its own
  std::uint32_t index = 0;          // the target's index (16 bits in the game; the message names it as its damageable)
};

// The answer for one target: ok is the game's check (true: in range, the game keeps it); at most one message, for a change.
struct ConeStep {
  bool ok = true;
  std::optional<OverchargeLink> link;
  std::optional<OverchargeUnlink> unlink;
};

class ConeLinks {
 public:
  // Checks one target of one bubble at nowMs. client is this client's use, which the boost of its own damageable is written to.
  ConeStep Check(const ConeInput& in, ClientUse& client, std::uint64_t nowMs) {
    ConeStep step;
    const int angle = nevr_powerboost::ConeAngle(in.radius);
    if (nevr_powerboost::BubbleOf(angle) != nevr_powerboost::Bubble::kPowerBoost) return step;  // not POWER BOOST's: the game decides
    const float fromHead[kVec3] = {in.target[0] - in.head[0], in.target[1] - in.head[1], in.target[kZ] - in.head[kZ]};
    if (SquaredLength(fromHead) < kOwnerHeadSquared) {
      step.ok = false;
      return step;
    }
    // The aim is the head (the origin is the head's position), so the distance is the one just measured.
    const float dist = std::sqrt(SquaredLength(fromHead));
    if (dist < nevr_powerboost::kOwnerMinDist) {
      step.ok = false;
      return step;
    }
    const float off = nevr_powerboost::AngleTo(in.orient, in.axis, fromHead, dist);
    const nevr_powerboost::ConeVerdict verdict =
        nevr_powerboost::ConeDecide(table_, in.bubble, in.dcs, in.index, in.radius, angle, dist, off, nowMs);
    step.ok = verdict.ok;
    if (verdict.send) Changed(in, verdict.ok, client, nowMs, step);
    return step;
  }

 private:
  static float SquaredLength(const float v[kVec3]) { return v[0] * v[0] + v[1] * v[1] + v[kZ] * v[kZ]; }

  // EC's LinkState, client half. A link or unlink of this client's own damageable (made by another bubble) sets its boost: to the
  // use's seconds left from now when linked, to now when not. Then the message: a link with the use's claim, or an unlink; nothing
  // when this client has no use within the window (LinkMarker is 0).
  static void Changed(const ConeInput& in, bool linked, ClientUse& client, std::uint64_t nowMs, ConeStep& step) {
    const std::uint32_t damageable = in.index & kDamageableMask;
    const std::uint32_t left = nevr_powerboost::LeftSeconds(client.use, nowMs);
    if (client.use.usedAt != 0 && in.dcs == client.dcs && damageable == client.damageable) {
      client.boostedUntilMs = linked ? nowMs + static_cast<std::uint64_t>(left) * kMsPerSecond : nowMs;
    }
    if (nevr_powerboost::LinkMarker(client.use, linked, nowMs) == 0.0f) return;
    if (linked) {
      step.link = OverchargeLink{damageable, client.use.drPermille, left, client.use.rez};
    } else {
      step.unlink = OverchargeUnlink{damageable};
    }
  }

  nevr_powerboost::ConeTable table_;
};

}  // namespace nevr_combat::overcharge
