/* The observe build's fire counters (#2875, seam B2): a count of the calls of two libr15 functions, and nothing else.
 *
 *   CR15NetBulletCS::FireBullet          JUMP_SLOT 0x36f3cf8 -> function ELF 0x210c9c4 (dronemuzzle_targets.h)
 *   CR15NetAutoTargetCS::FireBulletLocal JUMP_SLOT 0x36c37a8 -> function ELF 0x210bff8 (dronekill_targets.h)
 *
 * Each handler calls the game's own function first, with every argument passed on unchanged, then makes one relaxed atomic
 * increment of its own counter and returns the original's result. It writes no line, reads no argument for any use and stores
 * none: no event ring, no per-call record. observe_weapon_poller.h drains the counters once per tick and writes one line per window.
 *
 * Departure (ADR 0051 rule 3 forbids a wrapper on a hot function): this install is the measurement ADR 0038 decision 2 asks for,
 * and whether these two functions are hot is what it measures. The call rate is not measured yet (no headset run). The departure is
 * a debt row in the commit's Decisions section, ended when the counted rate is known.
 *
 * Chain, not owner (ADR 0039 rule 2, ADR 0034). Combat pins the same two slots, but none of its installs runs in an observe APK:
 * dronekill has no module row and dronemuzzle is not installed (combat_install.cpp, the module table), and the one installer that
 * remains on FireBullet, bullet_velocity_guard, installs only when combat::Active() is true (combat_install.cpp, the step runner's
 * gate). A counting hook changes neither arguments nor results, so with combat forced on it is a chain member, and the newest
 * handler calls through it.
 *
 * Built with -fno-exceptions, like every translation unit that includes callback_thunk.h. This header names no nlohmann type.
 */
#pragma once

#include <cstdint>

#include "quest/sentinel/got_hook.h"

namespace nevr_quest::observe_weapon {

// Plain values of the two game signatures, as the combat modules name them: FireBullet's x0..x7 and FireBulletLocal's
// (this, handle, C3Vector in s0..s2, flag). A C3Vector passed by value is three floats, the same ABI as the game's.
struct C3Vector {
  float x;
  float y;
  float z;
};
using FireBulletSig = std::uint64_t(std::uint8_t* bcs, std::uint64_t handle, const void* gun, float damage, const void* quat,
                                    const void* vel, std::uint64_t remote, std::uint64_t flag);
using FireBulletLocalSig = void(void* self, std::uint32_t handle, C3Vector vel, std::uint32_t flag);

// The counts since the last TakeCounts.
struct Counts {
  std::uint64_t fireBullet = 0;
  std::uint64_t fireBulletLocal = 0;
};

// What the install did, one status per hook, and the link-time slot each one names.
struct InstallResult {
  bool libraryFound = false;
  sentinel::GotStatus fireBullet = sentinel::GotStatus::kModuleNotLoaded;
  sentinel::GotStatus fireBulletLocal = sentinel::GotStatus::kModuleNotLoaded;
  std::uint64_t fireBulletSlot = 0;
  std::uint64_t fireBulletLocalSlot = 0;
};

// Installs both hooks into the libr15 `lookup` returns. Each hook's slot must hold the pinned function (base + ELF address) and the
// patched build ID must match; a refused hook is left out and its status says why. Nothing is counted for a refused hook.
InstallResult InstallHooks(sentinel::ImageLookup lookup) noexcept;

// Reads and zeroes both counters (one atomic exchange each).
Counts TakeCounts() noexcept;

// Test seam: releases both hook handles and their thunks, and zeroes the counters, so a test can install into a new image.
void ResetForTest() noexcept;

}  // namespace nevr_quest::observe_weapon
