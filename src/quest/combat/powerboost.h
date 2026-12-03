// Not installed in this build: the combat install table (combat_install.cpp) has no row for this module, nothing calls its Install and no
// config.yaml key turns it on. The file describes the module as written.
/* POWER BOOST, the client half (#2187, docs/adr/0046, docs/quest/combat/powerboost.md; rows R53, R55, R56): the heal bubble's link log and its
 * aiming cone. It reads no heal amount, swallows nothing and sends nothing.
 *
 *   stage 1 (read-only): a wrapper on CR15NetHealBubbleCS::SetTargetInsideBubble (its JUMP_SLOT) records what the heal bubble's link call is
 *     given. Every call goes on to the game's function untouched.
 *   stage 2 (cone): ResolveBody's JUMP_SLOT holds an assembly entry (powerboost_thunk.inc, callback_thunk.h rule 7) that acts on the one
 *     call UpdateActiveHealBubble makes per target (return address base + 0x215799c); a target outside the owner's +z cone gets a far
 *     stand-in body, so the game's own radius test leaves it unlinked.
 *
 * Link messages. The cone's verdict changes what the game links on this headset only. ConeDecide (runtime/patch/powerboost_rules.h) also
 * says when a change should be told to the server (`send`), and this module has no sender for it: the Quest has no counterpart of PC's typed
 * OverchargeLink message (src/combat/overcharge), and the heal-amount markers EchoCombat's script patch carried (a heal of 1,000,000 or more:
 * use, link, unlink) are decoded and sent by neither platform (runtime/patch/powerboost_rules.h holds no marker band). A marker amount that
 * reaches this headset is the game's heal.
 *
 * Switch. The stage is Install's argument, an integer: 1 or 2 installs that stage (kDefaultStage is 2); 0 and anything else installs
 * nothing.
 *
 * Arena (same APK). Every install happens on the combat APKs, which also play Echo Arena. The module acts only while a combat map
 * or the combat lobby is loaded and no Echo Arena level is (InScope(): the game tick asks the combat level answer, combat_scope.h, once every
 * kScopeEveryFrames frames, one `LastLook()` record judged by `InCombatOrLobby`, and keeps the answer in an atomic; with no tick seen yet, the answer
 * is "not combat"). Each wrapper tests that atomic; every in-scope body (and the cone's continuation) then starts with `scope::LookIsFresh()`
 * (src/quest/combat/README.md rule 9), so while the tick is stopped a combat answer older than a second (kStaleAfterMs) passes every call on, though
 * the atomic still says combat. Anywhere else the
 * wrapper only calls the game's function, the entry passes every call on, and nothing is logged or filtered. The module reads the scope
 * row's answer, and the install refuses (`scope_not_live`) when the answer cannot change.
 *
 * Frequency (ADR 0038). ResolveBody has 771 callers and runs many times per frame: the entry's path for every call but the cone's is 10
 * instructions (bti, two adrp/add/ldar pairs, cmp, b.eq, br). SetTargetInsideBubble is called once per bubble target per update of a heal
 * bubble; its thunk's arena path is the thunk's counter, two acquire loads, one acquire load of the scope and the game's call. In scope each
 * call adds one clock read (`LookIsFresh`, CLOCK_MONOTONIC through the vDSO, no system call) before its work; docs/quest/combat/powerboost.md "Arena" gives the host cost.
 * KNOWN-WRONG #2785: ResolveBody's calls per frame are not measured as ADR 0038 decision 2 asks (ADR 0038 debt row 1).
 *
 * Owner (ADR 0039). This file owns the two words.
 *
 * Origin. The reference build's runtime/native/afkxr/afk_powerboost.cpp (1357409; docs/audits/2026-11-05-q15t-origin-citations.md rows
 * 244-254, 273), and the EchoCombat plugin/powerboost.cpp rules it ports: the cone filter :574-623, the link state :487-505, the
 * owner's 0.3 m :585, the +z axis :224, the diagnostic rate :610-620. runtime/patch/powerboost_rules.h names the rest.
 *
 * Lines (sentinel log), each a `combat_powerboost_*` event:
 *   hook       {"hook":"link|resolve","slot_vaddr":"0x..","status":"<GotStatus>"}   Info, Error when refused
 *   install    {"result":"installed|partial|refused|off","stage":<n>,"asked_stage":<n>,"reason":"..","consequence":".."}
 *   link       {"bubble":..,"target":..,"x":"..","y":"..","z":"..","arg":..}   one per (bubble, target) change, at most once a second
 *   cone       {"target":..,"dist_m":"..","max_m":"..","off_deg":"..","max_deg":..,"verdict":"LINK|no"}   at most twice a second
 *   capped     {"kind":"..","cap":<n>}   once per kind, when its cap is reached
 *   scope      {"in_combat":0|1,"kind":"combat_or_lobby|echo_arena|other|no_look|stale","level":"0x.."}   each change of the class, the first 64
 *
 * Built with -fno-exceptions, like every translation unit that includes callback_thunk.h.
 */
#pragma once

#include <cstdint>

#include "quest/combat/combat_install.h"
#include "quest/combat/powerboost_targets.h"
#include "quest/sentinel/got_hook.h"

namespace nevr_quest::combat::powerboost {

struct PhTarget {  // CPhTarget, 24 bytes (returned through x8 by CPhysicsCS::PrimaryBody)
  std::uint64_t w[3];
};

struct Fns {
  const std::uint8_t* (*resolve)(const PhTarget* target);       // CPhTarget::ResolveBody (the real one)
  PhTarget (*primary)(const void* physics, std::uint32_t handle);  // CPhysicsCS::PrimaryBody(SCompactPoolHandle) const
};

enum Stage : int { kOff = 0, kRead = 1, kCone = 2 };
inline constexpr int kDefaultStage = kCone;
// The scope is asked again once every this many game frames (about 2.25 times a second at 72 Hz: 32 frames is about 444 ms).
inline constexpr std::uint32_t kScopeEveryFrames = 32;

// The two engine functions by exported name (dlsym on the loaded libr15.so), each required to be at base + its pin. False when one is
// missing or elsewhere.
bool ResolveFns(std::uintptr_t base, const Pins& pins, Fns* out) noexcept;

// The step on the loaded libr15 with `stage`. Fixed status tokens: "installed", "partial", "refused", "off", "already_ran", "scope_not_live",
// "module_not_loaded", "no_build_id", "build_id_mismatch", "tick_table_full", "hook_failed".
ModuleResult Install(int stage) noexcept;
// The same on the image `lookup` finds, with `pins`, and `fns` (null: ResolveFns).
ModuleResult InstallAt(sentinel::ImageLookup lookup, const Pins& pins, int stage, const Fns* fns) noexcept;

// The game tick (combat_tick.h): the CR15Game, for the scope (a new game asks it at once).
void GameTick(std::uintptr_t game) noexcept;
// Whether the module may act now: a combat map or the combat lobby is loaded (the cached answer of the game tick).
bool InScope() noexcept;

struct Stats {
  std::uint32_t links, coneCalls, coneRejects, scopeChecks;
  int stage;       // the stage that is on (1..2), 0 when nothing is installed
  bool coneArmed;  // the entry is in ResolveBody's slot and the cone is live
};
Stats CurrentStats() noexcept;

// ---- test support ------------------------------------------------------------------------------------------------------

void SetClockForTest(std::uint64_t (*nowMs)()) noexcept;
// What the entry's continuation runs for the one call it acts on.
const std::uint8_t* ConeAtForTest(const PhTarget* target, const std::uint8_t* frame, std::uintptr_t dcs) noexcept;
// The image lookup Install uses; nullptr restores sentinel::FindLoadedImage.
void SetImageLookupForTest(sentinel::ImageLookup lookup) noexcept;
void SetPinsForTest(const Pins* pins) noexcept;
// The two words the entry reads.
std::uintptr_t ConeRetForTest() noexcept;
std::uintptr_t NextForTest() noexcept;
// Forgets the hooks, the thunks, the tables, the scope and the counters.
void ResetForTest() noexcept;

}  // namespace nevr_quest::combat::powerboost
