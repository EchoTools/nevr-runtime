/* Three guards on the lobby cosmetics renderer (CR15NetCustomizationRenderer), installed all or none (#2178).
 *
 * What the game does and what each guard does (store libr15; cosmetic_guards_targets.h has the addresses).
 *  R31 LoadMeshData: loads one player's cosmetics into a context. The guard marks the context live and "load in flight" (under one mutex) before the
 *      game's function runs. While a combat map or the combat lobby is loaded (combat_scope.h `SeenCombatOrLobby`, believed only while its look is fresh) it refuses a load, answering 1
 *      (the stock failure value: CreateContext passes it to OutputError and, on a nonzero answer, destroys the empty context and answers NULL; the
 *      refusal also writes a game error line), when the render-target layout pool has fewer than kLayoutMargin (64) free slots. The game traps
 *      (brk, in RegisterRTLayout 0x19829bc) only when no slot is free as a layout registers; 64 is a margin for the layouts one load registers and is not
 *      read from the game. In an arena match the load goes to the game's function unchanged, trap included: no pool word is read and no level is scanned. An
 *      unreadable or null pool pointer never refuses. When the combat level answer cannot change (`scope::Live()` is false at install: the tick or the scope
 *      row's refresh is not installed) the refusal never acts and the install line says `pool_refusal: off_scope_not_live`; the destroy and Grow guards, which
 *      need no level, are installed all the same.
 *  R32 DestroyContext: the guard runs the game's destroy only for a live context with no load in flight and no destroy already running. Every other
 *      destroy is dropped (answer 0): the destroy of a context being loaded, being destroyed on another thread, or at an address no live context holds
 *      (a stale second destroy). A null context goes to the game's function, which returns at once. More than kMax (256) contexts at once: the
 *      overflow context's load goes to the game's function but is not tracked (`untracked` in the stats line), so its destroy is dropped and the
 *      game's destroy is not run for it; that destroy's `why` is "untracked: its load found the table full (256 contexts)" (the last 64 overflow contexts are
 *      remembered; a destroy of any other unknown address, or a second destroy of the same one, is "not live: no context holds this address"). One Warning, once.
 *  R33 CTableXT<SR15NetCustomDrawData>::Grow: the guard does Grow's resize itself (CMemBlock::Resize, called by its exported address, keep 1) and checks
 *      it. A table that would be written through NULL (the resize failed, an add of 0, or room left but the data NULL) is made a consistent empty one and
 *      Grow is given a spare element that is in no table: that player's cosmetics are not drawn. The spare is a fresh 64-aligned element, or, when that
 *      allocation fails, one of kSpares allocated at install, used round robin, so Grow never gets a NULL element.
 *
 * All or none. The three hooks go in one after the other; when one is refused (the manager has already rolled its own failed install back) the hooks
 * before it are removed with the manager's Remove and every thunk is disarmed, so no slot stays swapped. The install line says which hook was refused.
 *
 * Which APKs (docs/adr/0046 rule 5). It runs where combat::Active() is true: the combat variants. Its switch is `combat.cosmetic_guards` in config.yaml
 * (default true). The `cosmetic_guards.off` file is no longer read; one found in the data directory (legacy_switch.h) is a Warning that names the key.
 *
 * Arena (same APK). The destroy and Grow guards act in EVERY level, on purpose: they guard code arena shares (the lobby, where cosmetics load) and act
 * only where the game would otherwise crash or destroy a context it is not tracking (a destroy racing a load, a draw table written through NULL); a
 * scope by level would leave the lobby unguarded. The pool refusal changes what a load returns, so it is scoped (above): in an arena match it never acts, and
 * the arena path of a load is the two relaxed loads of the scope word and the bookkeeping above, with no read of the game's memory.
 * Everything else passes the game's own arguments to the game's own function. Cost in arena: per cosmetic load (per player join or lobby change): one
 * mutex lock and unlock pair around a scan of the 256-entry table and one atomic load; per destroy: the same lock and scan; per draw-table Grow: one
 * read of the table header. In a combat map or lobby a load also pays three never-faulting reads for the pool state. The rates are not known: `combat_cosmetic_guards_stats` counts them
 * (ADR 0038); host numbers per call are in docs/quest/combat/cosmetic_guards.md. Not measured on a headset.
 *
 * Install. The patched build ID, then the code words (cosmetic_guards_targets.h), then the Resize export (looked up with dlsym on the loaded libr15 and accepted
 * only at exactly base + its pinned address), then the install-time spares, then the three JUMP_SLOTs, each of which must hold its function itself.
 * It registers in combat::InstallNormal()'s table after voipdrop.
 *
 * Owner (ADR 0039). This file owns whether a destroy, a load and a draw-table growth of the cosmetics renderer reach the game's function.
 *
 * Origin. Written here on the reference build's `afk_cosmetic_guards.cpp` (Ducky's echoquest-combat;
 * docs/audits/2026-11-05-q15t-origin-citations.md rows 29-33 and 148: afk_cosmetic_guards.cpp:1,63-65,73-95,100-101,168-285 and afk_tap.cpp:174). The layout-pool refusal and the 34 code-word pins are additions to the source's.
 *
 * Lines (sentinel log):
 *   install  {"event":"combat_cosmetic_guards_install","result":"installed|refused|off","reason":"ok|off_config|<token>","load":..,"destroy":..,"grow":..,
 *             "pool_refusal":"combat_map_or_lobby|off_scope_not_live","layout_margin":64,"consequence":".."}  Info for installed and off, Error for refused
 *             (+ `which` and the hook's status for slot_refused, `rollback` the status of the first removal; pinned_word_mismatch: "pin" (the word's name),
 *             "vaddr", "found", "expected")
 *   loads    {"event":"combat_cosmetic_guards_loads","loads":<n>,"pool_read":1,"layouts_used":<n>,"layouts_capacity":<n>}  Info at every 32nd load, at most 32 lines;
 *            when the pool was not read for that load: {"loads":<n>,"pool_read":0,"msg":".."} with no layouts fields
 *   refused  {"event":"combat_cosmetic_guards_load_refused","layouts_used":..,"layouts_capacity":..,"refused":<n>,"consequence":".."}  Info for the first 16 refusals
 *            and every 50th
 *   dropped  {"event":"combat_cosmetic_guards_dropped","ctx":"0x..","why":"..","dropped":<n>,"consequence":".."}  Info, the first 16; then
 *            {"event":"combat_cosmetic_guards_drops_total","dropped":<n>}  Info at every 50th drop, at most 16
 *   draw     {"event":"combat_cosmetic_guards_draw_failure","entries":..,"bytes":..,"in_use":..,"why":"..","failure":<n>,"consequence":".."}  Warning, the first 16;
 *            then {"event":"combat_cosmetic_guards_draw_failures_total","failures":<n>} Warning at every 50th, at most 16
 *   full     {"event":"combat_cosmetic_guards_full","max":256,"consequence":".."}  Warning, once
 *   cap      {"event":"combat_cosmetic_guards_log_cap","lines":"loads|load_refused|dropped|drops_total|draw_failure|draw_failures_total","cap":<n>,"msg":".."}  Warning, once per
 *            kind, written by the first line over its cap (line_budget.h); the counts go on in the stats line
 *   stats    {"event":"combat_cosmetic_guards_stats","loads":..,"loads_refused":..,"destroys_dropped":..,"grow_failures":..,"untracked":..,"final":0|1,"consequence":".."}
 *            Debug every kStatsEvery loads (a power of two), Info once at the end of the process when the guards are installed
 *   legacy   {"event":"combat_cosmetic_guards_legacy_switch","key":"combat.cosmetic_guards","file":"cosmetic_guards.off","consequence":".."}  Warning
 *
 * Built with -fno-exceptions, like every translation unit that includes callback_thunk.h.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "quest/combat/combat_install.h"
#include "quest/combat/cosmetic_guards_targets.h"
#include "quest/sentinel/got_hook.h"

namespace nevr_quest::combat::cosmetic_guards {

inline constexpr unsigned kStatsEvery = 1024;  // a Debug stats line every this many loads (a power of two)

// The engine function the guard calls: CMemBlock::Resize(block, bytes, keep).
struct Fns {
  void (*resize)(void* block, std::uint64_t bytes, std::uint32_t keep);
};

// True (and `out` filled) only when `resize` is exactly at base + pins.fnResize (the address the pinned word table was derived at).
bool ResizeMatches(std::uintptr_t base, const Pins& pins, const void* resize, Fns* out) noexcept;

// Installs on the libr15 `lookup` finds. `fns` is Resize (nullptr: dlsym on the loaded libr15, checked by ResizeMatches; a Fns with no function is a
// missing export). `on` is combat.cosmetic_guards; Logs one
// combat_cosmetic_guards_install line. A module that is off by its switch answers `off` (status "off_config").
ModuleResult InstallAt(sentinel::ImageLookup lookup, const Pins& pins, const Fns* fns, bool on) noexcept;

// The table's row: InstallAt on the loaded libr15 with the production pins, the production Resize lookup and the data directory.
ModuleResult Install(bool on) noexcept;

struct Stats {
  unsigned loads;             // LoadMeshData calls that reached the handler
  unsigned loadsRefused;      // refused for a nearly full layout pool
  unsigned destroysDropped;   // destroys not passed on
  unsigned growFailures;      // draw tables made empty with a spare element
};
Stats CurrentStats() noexcept;

// The table's end-of-process step: writes the final combat_cosmetic_guards_stats line when the guards are installed, nothing otherwise.
void NoteEnd() noexcept;

// ---- test support ------------------------------------------------------------------------------------------------------

// How Install finds libr15 (production: the loaded image). nullptr restores production.
void SetImageLookupForTest(sentinel::ImageLookup lookup) noexcept;
// What the install's lookup of the Resize export answers (production: dlsym on the loaded libr15). nullptr restores production.
void SetSymbolLookupForTest(const void* (*lookup)(const char* symbol)) noexcept;
// The allocator the spare elements come from (nullptr: posix_memalign).
void SetMemalignForTest(int (*memalign)(void**, std::size_t, std::size_t)) noexcept;
// Forgets the hooks, clears the thunks, the live-context table, the counters and the log budget.
void ResetForTest() noexcept;

}  // namespace nevr_quest::combat::cosmetic_guards
