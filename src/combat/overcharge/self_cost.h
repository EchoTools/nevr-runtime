// self_cost.h: OVERCHARGE's cost to its user, the shared rule. While a use's window is open the server takes SelfDamagePerTick from the user
// every SelfDamageTickMs, never the last point of health unless the cost is lethal (SelfCostDamage, overcharge_rules.h). This is the server half
// of EchoCombat's AddSelfDamage and SelfDamageTick (he_is_the_cat's plugin/powerboost.cpp, heisthecat31/EchoCombat, c3ff4b54), which the former
// src/runtime/combat/powerboost.cpp ran from the heal bubble update; the clock here takes the game's frame, so it needs no hook on that function.
//
// The clock holds one slot for each user whose window is open. It reads the windows from the OverchargeRules the server already keeps (a window is
// opened by Use, and a later use re-arms the cost), so it needs no second record of who used OVERCHARGE. A platform binding supplies three things:
// whether the sender owns the damageable its use names (a client names it, so the server must not take the cost from a damageable the
// sender does not own), the step (the read of the user's vitals and the damage through the game's apply path), and the logs. This header includes no
// platform header and does not log.
//
// A slot lives as long as its window: a user whose cost ended (dead or faulted) keeps its slot, marked done, so the window that is still open does
// not start the cost over each frame; a later use (a window that ends later) re-arms it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "combat/overcharge/overcharge_rules.h"

namespace nevr_combat::overcharge {

// Whether OVERCHARGE ships with its cost to its user. This is the owner's decision, not the component's: the cost can be taken only once the
// server can show that a use's damageable belongs to its sender (ADR 0050 section 3, open). Off, the cost path does not run and OVERCHARGE is
// complete without it; on, the PC edge runs the clock and the charge step, and the ownership answer (combat.cpp's OwnsDamageable) must land
// with the switch, or every use is refused as owner_unverified. The value below is this tree's state until the owner decides: off (no cost is
// taken). This line is the single point the decision flips at: tools/internal/combatwiring pins that the switch is read at exactly one place,
// so setting it changes the cost path and nothing else.
inline constexpr bool kSelfCostShips = false;

// Whether the cost path runs on a process of this role: a server, and only when the owner's switch is on. The PC edge computes its
// self-cost flag through this one call, so nothing else in the edge reads the switch.
constexpr bool SelfCostEnabledFor(bool ships, bool isServer) noexcept { return ships && isServer; }

// powerboost.cpp's `SelfDamage g_self_damages[16]`: one slot for each user whose cost is running.
inline constexpr std::size_t kSelfCostSlots = 16;

// What one tick's step did. kApplied: the cost was taken, or was nothing to take (a survivable amount of zero). kEnded: the user is dead, so the
// cost ends with the use (SelfCostDamage gives 0 to a dead user, and Cat's tick freed the slot). kFaulted: the step could not read or apply, so the
// cost ends (Cat: "damaging the user faulted, stopped").
enum class SelfCostStep : std::uint8_t { kApplied, kEnded, kFaulted };

// Why a window's user pays no cost, for the binding's log.
enum class SelfCostRefusal : std::uint8_t { kNoFreeSlot, kNotOwned };

class SelfCostClock {
 public:
  // One server frame at nowMs. For each user whose window is open in `rules` a slot is started (or re-armed when a later use moves the window's end
  // later); each running slot whose tick is due takes `step(damageable)`. `owns(peer, damageable)` says whether the peer that opened the window
  // owns the damageable it named; a window it does not own is skipped and `refused(damageable, kNotOwned)` is called for it each frame it is seen,
  // so the binding can log it once.
  // `started(damageable, endMs)` is called once for each slot that starts or re-arms. A user whose window is gone loses its slot. A window past the
  // kSelfCostSlots-th is not started and `refused(damageable, kNoFreeSlot)` is called each frame it is seen, so the binding can log it once.
  // Windows of different peers that name the same user (the index of the handle) share one slot and run to the latest end.
  template <class Owns, class Step, class Started, class Refused>
  void Tick(const OverchargeRules& rules, std::uint64_t nowMs, Owns&& owns, Step&& step, Started&& started, Refused&& refused) {
    for (Slot& s : slots_) s.seen = false;
    rules.ForEachOpenSelf(nowMs, [&](std::uint64_t peer, std::uint32_t damageable, std::uint64_t endMs) {
      // A window whose sender does not own the damageable it names takes no part: no slot, no end that a later window could extend.
      if (!owns(peer, damageable)) {
        refused(damageable, SelfCostRefusal::kNotOwned);
        return;
      }
      Slot* found = FindSlot(damageable);
      if (found != nullptr) {
        if (!found->seen) {
          found->seen = true;
          found->frameEndMs = endMs;
        } else if (endMs > found->frameEndMs) {
          found->frameEndMs = endMs;
        }
        return;
      }
      Slot* free = FreeSlot();
      if (free == nullptr) {
        refused(damageable, SelfCostRefusal::kNoFreeSlot);
        return;
      }
      *free = Slot{true, true, false, damageable, endMs, endMs, nowMs + kSelfDamageTickMs, true};
    });
    for (Slot& s : slots_) {
      if (!s.occupied) continue;
      if (!s.seen || nowMs >= s.endMs) {
        s = Slot{};
        continue;
      }
      if (s.fresh) {  // a new slot: it starts once, at the latest end of the windows that named the user this frame
        s.fresh = false;
        s.endMs = s.frameEndMs;
        started(s.damageable, s.endMs);
      } else if (s.frameEndMs > s.endMs) {  // a later use: the cost starts over (Cat's AddSelfDamage replaced the slot)
        s.endMs = s.frameEndMs;
        s.nextMs = nowMs + kSelfDamageTickMs;
        s.done = false;
        started(s.damageable, s.endMs);
      }
      if (s.done || !SelfCostTickDue(nowMs, s.nextMs, s.endMs)) continue;
      s.nextMs = NextSelfCostTickMs(nowMs, s.nextMs, kSelfDamageTickMs);
      if (step(s.damageable) != SelfCostStep::kApplied) s.done = true;  // the cost ends; the slot stays until its window is gone
    }
  }

  // The number of users whose cost is running.
  std::size_t Running() const {
    std::size_t n = 0;
    for (const Slot& s : slots_) n += s.occupied && !s.done ? 1 : 0;
    return n;
  }

  // The number of slots held, running or done.
  std::size_t Held() const {
    std::size_t n = 0;
    for (const Slot& s : slots_) n += s.occupied ? 1 : 0;
    return n;
  }

 private:
  struct Slot {
    bool occupied = false;
    bool seen = false;       // this frame
    bool done = false;       // the cost ended; the window may still be open
    std::uint32_t damageable = 0;
    std::uint64_t endMs = 0;       // the end the cost runs to
    std::uint64_t frameEndMs = 0;  // the latest end of the windows seen this frame
    std::uint64_t nextMs = 0;
    bool fresh = false;            // started this frame: `started` is called once the frame's windows are all seen
  };

  // A user is matched by the low 16 bits of its handle, as Cat's slot match and the rules' SelfOpen do (the index; the high bits are a generation).
  Slot* FindSlot(std::uint32_t damageable) {
    for (Slot& s : slots_) {
      if (s.occupied && (s.damageable & kDamageableIndexMask) == (damageable & kDamageableIndexMask)) return &s;
    }
    return nullptr;
  }
  Slot* FreeSlot() {
    for (Slot& s : slots_) {
      if (!s.occupied) return &s;
    }
    return nullptr;
  }

  std::array<Slot, kSelfCostSlots> slots_{};
};

}  // namespace nevr_combat::overcharge
