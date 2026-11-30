// Not installed in this build: the combat install table (combat_install.cpp) has no row for this module and nothing calls its Install, so `combat.ec`
// has no effect. The file describes the module as written.
/* The EC client (#2187, docs/quest/combat/ec.md, docs/adr/0046): the Quest side of the EC network client and the writer of EC's spare page
 * `re33_ec_page` (sentinel/ec_page.h), which the EC script libraries read. Namespace nevr_quest::combat::ec.
 *
 * What it does, on a combat map or the combat lobby only (see "Arena"):
 *   - the libc recvfrom / sendto slots of libr15 (thunks): a datagram of exactly 16 bytes with both EC magics and a known type is the EC
 *     network's and is not handed to the game (tokens 'V' 'P' 'T' 'O' into the page, 'K' a drone killed on the server, 'A' and 'M'
 *     counted); the busiest sendto destination of the last second is the server;
 *   - a thread that, every 5 ms, turns the page's use counters into 'V' / 'P' / 'T' / 'O' packets sent twice to the server, sends the hello
 *     'H' every 2 s (the server's relay subscription; only while the game still sends to the server, and at most a few to one that never
 *     states EchoCombat, #2242), writes the page's "the server states EchoCombat" word (+0x40) and, with the `hide`
 *     word, hides EC's three tac mods (smoke, buff, point: the tac-mod list's last three) from the list on a server that does not state it;
 *   - the server's match control (#2242; PC: veilnet.cpp Handle): a 'G', 'R' or 'L' from the current server (the picked one, while the game
 *     still sends to it, at its address and port) is decoded by combat/legacy_wire/rules_word_rules.h, the same functions PC calls: 'G' writes
 *     the shown bytes of the RULES mailbox (page +0xec0, runtime/combat/rules_state.h; ec_core.h kRulesMailbox), 'R' its T (+0x08), 'L' is
 *     recorded only; on a server that does not state EchoCombat the thread puts the 'G' bytes back to zero, as PC's UpdateGearLists. A
 *     Quest headset is a client: no server half. Not on the Quest (KNOWN-WRONG #2788): the script hooks that read the mailbox, the RULES
 *     page's text pointer at +0x24, and PAUSE allowed at +0x35 (on PC derived from the match-live byte +0x2F the orb script hook writes);
 *   - CR15NetGame::LobbySettingsCB(SMsg) (GLOB_DAT thunk, #2333): the server's features from the lobby settings it gives its clients
 *     (runtime/compat/server_features.h), the gate the hide follows; a session in another lobby clears them (compat/session_router.cpp);
 *   - the WriteLogV slots of libr15, libpnsovr.so and libpnsrad.so (thunks, ec_targets.h says why WriteLogV): the profile-update line
 *     "[NSUSER] sent profile update: %s" names the selected tac mod, which is stored at page +0xe80 (with the `equip` word);
 *   - ReloadEquipmentConfig / UnloadEquipmentConfig (thunks): the gate the hide holds, so the list is never read while it is rebuilt.
 * The two platform libraries load after the combat step: their hooks go in from the module-loaded observer (integration/post_load.h) when each
 * library is reported loaded, and at install for one already loaded; a library mapped again is hooked again.
 *
 *   OnNetTick       called at the end of every recvfrom on the game's own socket, by the thread that received a datagram of the server on it (up
 *                   to 4 callbacks, in registration order), on a combat map or the combat lobby only. powerboost's link / unlink sends and
 *                   ecfx's tick hang here.
 *   OnDroneKilled   the handler a first-time 'K' datagram (a drone's health ran out on the server) goes to, on the libr15 thread that called
 *                   recvfrom. dronekill registers it.
 *
 * Arena (same APK). Every hook is installed while a player is in an arena match. The scope is `InCombatScope()`: a cached atomic the ec thread
 * refreshes at most every 250 ms from one record of the combat level answer (combat_scope.h `LastLook`, read whole on this thread; `InCombatOrLobby`
 * on it, and its class and level on the `combat_ec_scope` line); it is true only while a combat map or the combat lobby is loaded and the answer is
 * fresh, so the arena lobbies, an Echo Arena level and an answer the game thread stopped refreshing for a second are out of scope. A torn read of
 * the answer (no whole record in four tries) is named `no_look` and is out of scope until the next read, 250 ms later (it fails closed). A level
 * change reaches this thread within about 500 ms: the look is made at most every 250 ms and this thread reads at most every 250 ms, plus up to one
 * game frame. A stopped game tick takes this thread out of scope within 1 s plus 250 ms of the tick's last look: the freshness test is made at this
 * thread's own looks, at most 250 ms apart (ec.cpp `kScopeEveryMs`). The module reads
 * the scope row's answer (combat_install.cpp `ScopeNormal()` has no term for `combat.ec`: the table does not install it), and the install refuses
 * (`scope_not_live`) when the answer cannot change. Out of scope the recvfrom and
 * sendto handlers call libc and return (one acquire load and a branch above the thunk), no datagram is consumed, no net tick runs, the thread
 * sleeps 250 ms between looks and sends nothing. Two things act everywhere, on purpose: the WriteLogV handler stores a selected tac mod in
 * re33_ec_page (memory of ours that no arena code reads; a selection made in a menu must reach the combat lobby), and the gear gate takes its
 * mutex around ReloadEquipmentConfig / UnloadEquipmentConfig (an event, not a frame) so a rebuild that started before the scope changed is
 * never read half-built.
 *
 * Config (`combat:` in config.yaml): `ec` (default true), `ec_words` (default `types=VPTO equip hide`): the words are `types=<letters of VPTO>`
 * (the packet types this client carries; no word, an empty list or another letter: 'T' only), `equip` / `noequip` (store the selection or
 * only log it), `hide` (cut the list on a server without EC), `loctoken=<s>` (TEST: one LOC token every s seconds, 1..600). The switch files `ec.on`, `ec.off` and `ec_preset1.on` .. `ec_preset3.on` are no longer read: one found is a Warning
 * (`combat_ec_legacy_switch`) naming the key.
 *
 * Origin (rule 5 of src/quest/combat/README.md; docs/audits/2026-11-05-q15t-origin-citations.md rows 53-62, 188-209). The combat plugin's
 * `ec.cpp` / `ec_core.h` (imported in #1591), a port of the reference build's `runtime/native/afkxr/afk_ec.cpp` (at `1357409`: the slots :99,102, the platform
 * libraries :123-127,419-448) and `afk_ec_core.h` (:20-33 the page layout, :162-170,247 the tac mods). Its network rules are EchoCombat v2.0.0's
 * VeilNet, `plugin/veilnet.cpp`, shared with PC in `src/runtime/patch/ec_rules.h` (the header cites the lines it follows). The pins, the hidden
 * page with its exported alias, the WriteLogV hooks and the scope are ours.
 *
 * Lines (sentinel log, events `combat_ec_*`; the per-kind caps are in ec.cpp): install, hook, page, words, legacy_switch, scope, server,
 * answer, used, token, kill, sel, tacmods, skip, prelude, loc, wall, sum, platform, rules, round_time, map (the last three one record per
 * change, under one shared cap).
 *
 * Built with -fno-exceptions, like every translation unit that includes callback_thunk.h.
 */
#pragma once

#include <sys/socket.h>
#include <sys/types.h>

#include <cstdint>

#include "quest/combat/combat_install.h"
#include "quest/combat/ec_targets.h"
#include "quest/sentinel/got_hook.h"

namespace nevr_quest::combat::ec {

using NetTickFn = void (*)() noexcept;
using DroneKilledFn = void (*)(std::uint32_t index) noexcept;

// False when the table is full or `tick` is null. Safe before ec is installed: the callback is kept and runs once the wrappers are in.
bool OnNetTick(NetTickFn tick) noexcept;
// Replaces the handler (null clears it).
void OnDroneKilled(DroneKilledFn handler) noexcept;
// The local player's tac mod slot was set to `sym`: the selection is taken from it too (#2242, EchoCombat 2.0.8; PC: runtime/combat/tac_pick.cpp PickTacMod).
// Stores into the EC page's selection (+0xe80) when `sym` is a known tac mod that is not the selection already standing, and only with the
// `equip` word. equip_refire.h OnLocalTacMod calls it for every call on the local player's record of that slot. Safe from any thread.
void TacModPicked(std::uint64_t sym) noexcept;

// The words of `combat.ec_words` when the key is absent.
inline constexpr char kDefaultWords[] = "types=VPTO equip hide";

struct Switches {
  bool on = true;                // combat.ec
  const char* words = nullptr;   // combat.ec_words; null: kDefaultWords
};

// The step on the loaded libr15. Fixed tokens: "installed", "partial" (the net pair is in, a WriteLogV or the gear gate is not), "refused",
// "off", "already_ran", "scope_not_live" (the combat level answer cannot change: combat_scope.h Live), "module_not_loaded", "no_build_id",
// "build_id_mismatch".
ModuleResult Install(const Switches& switches) noexcept;
// The same on the images `lookup` finds, with libr15's `pins` and the three log libraries' `logLibs` (kPins and kLogLib in production).
ModuleResult InstallAt(sentinel::ImageLookup lookup, const Pins& pins, const LogLib* logLibs, const Switches& switches) noexcept;
// True once the net pair is in.
bool Installed() noexcept;

// The scope (see "Arena"): true while a combat map or the combat lobby is loaded. A cached load; never a read of the game.
bool InCombatScope() noexcept;
// Reads the scope again when `nowMs` is 250 ms or more past the last read (the ec thread calls it). Returns the scope.
bool RefreshScope(std::uint64_t nowMs) noexcept;

// One 5 ms pass of the thread. `now100` = CLOCK_MONOTONIC in 100 ns.
void Step(std::uint64_t now100) noexcept;

// The module-loaded observer: hooks a platform library's WriteLogV slot when the library is loaded.
void OnModuleLoaded(const char* name, void* handle) noexcept;

struct Stats {
  std::uint64_t sends, passed, consumed, capped;  // sendto calls, datagrams passed to the game, EC network datagrams consumed (in scope),
                                                  // EC datagrams past the per-call cap (passed to the game, and counted)
  std::uint64_t answers, tokens, dropped, kills, medi;
  bool answered;  // the current server states EchoCombat in its lobby settings (#2333, runtime/compat/server_features.h)
  bool haveServer;
  std::uint32_t serverAddr;
  std::uint16_t serverPort;
  int serverFd;
  bool hideWrite, equipStore, listOn;
  bool settingsOn;  // the lobby settings callback is hooked (#2333)
  std::uint32_t types;
  bool logLib[kLogLibs];  // which WriteLogV hooks are in
};
Stats StatsNow() noexcept;

// ---- test support ------------------------------------------------------------------------------------------------------
void SetNoThreadForTest(bool on) noexcept;
void SetClockForTest(std::uint64_t (*clock100)()) noexcept;  // the 100 ns clock the handlers and StatsNow read
// -1: the scope is read from the game (production); 0 or 1: the scope is that, whatever is loaded.
void ForceScopeForTest(int scope) noexcept;
// The image lookup Install and the observer use; nullptr restores sentinel::FindLoadedImage.
void SetImageLookupForTest(sentinel::ImageLookup lookup) noexcept;
void SetPinsForTest(const Pins* pins, const LogLib* logLibs) noexcept;
std::uint32_t GearGenForTest() noexcept;
// Marks the net pair as in without an install (for a module that asks Installed(): ecfx_test).
void SetInstalledForTest(bool on) noexcept;
void ResetForTest() noexcept;

}  // namespace nevr_quest::combat::ec
