#pragma once

// The translocator's rules (#2242 H-LOC), pure: what the stun burst is, what a LOC token decides, and when a teleport node starts
// its effect. Ported from he_is_the_cat's fix_loc_fx.py (read as text at 82ad7ba). The game-facing edge is
// runtime/combat/bindings/loc_script.cpp, which src/runtime/combat/combat.cpp installs under its veil gate. No OS header and no
// hook here: each rule takes its inputs as values, so a test runs it on numbers.
//
// The script is the stock translocator script (9398a165c004a9c0), which the game runs unchanged; the effect is two hooks on that
// script's bytes, installed through the script hook table (runtime/hook/script_hooks.h), which checks each row's bytes before it
// installs anything.
//
// 1. Teleport (rva 0x7040, FUN_180007040, dispatch key 0x3c80a3d4). The stock body is 9398a165c004a9c0.dll (sha256
//    59aad01e3ff3ebac...). Each claim's status, from the stock listing for script 9398a165c004a9c0 (full objdump, not in the repo)
//    and the shipped DLL's bytes. Each claim not confirmed here is listed, unconfirmed: the teleport export body is empty; the spawn
//    transplant needs no loaded detonator; the LOC_FX asset and the stun script; the LOC cells' data-side use; the config values are
//    hard-coded; the LOC sound; the spawn offsets shared with the drone port. The backlog's B008 register carries no row for these
//    yet, so none is cited here:
//    - prologue `4c 8b dc 49 89 5b 08 57` (mov r11,rsp; mov [r11+8],rbx; push rdi) at 0x180007040: confirmed (listing 7066-7068).
//    - dispatch key 0x3c80a3d4 leads to 0x180007040 (cmp at 0x180005986, jmp at 0x180005992): confirmed (listing 5257-5259).
//    - the body reads one argument, the node context in rcx (0x180007058, and 0x18000706f copies it to rdx): confirmed.
//      Cat's "four arguments, reads r8 and r9" is refuted: no instruction reads r8 or r9 in the body; r9 is never written
//      there, and r8 is first written as a call argument at 0x1800070e0. The hook forwards the four registers unchanged, which is
//      harmless.
//    - the state qword at +0x18 is read (cmp at 0x1800070bd): confirmed. Cat claims the first run is the path taken at state 0:
//      unconfirmed, the branch there is a signed `jg` and which path is the first run is not checked.
//    - the disabled byte at +0xDB is read (cmp at 0x1800070a5), and the body returns -1 when it is nonzero (0x1800070ae): confirmed.
//    - the name R15TELEPORTPLAYERNODE: Cat's, unconfirmed (the listing carries no symbol names).
//    On an enabled teleport node whose state is 0 the binding bumps the LOC use counter (kCounterRva, which VeilNet's watcher reads:
//    veilnet.cpp LOC_COUNTER_RVA and loc_uses; tree source, not a stock fact) and spawns the stun field's burst with the detonator's
//    spawn node. Then the original teleport runs.
// 2. Dispatch (rva 0x5910, one argument; the name execute_single_node is Cat's, unconfirmed). Confirmed: the prologue
//    `48 8b 41 10 ba 35 ee 39 e0` at 0x180005910 (listing 5231-5232), and the node id is read as [rcx+0x10] (movq 0x10(%rcx),%rax).
//    For every node the script runs, while a LOC token is held, the binding takes one token, when the effect can run (the detonator
//    is loaded), spawns the burst on that node's own puck, and restores the node's state, which the effect clears. A token is taken
//    once; a refused effect takes none.
//
// The translocator's sound is played by both hooks, on the same gate as the burst: right after the spawn, through the detonator
// script's own PLAYSOUND node (the shared surface, bindings/drone_script_surface.h PlaySoundEffect) with LOC_EVENT. Cat's
// fix_loc_fx.py does the same (its spawn and sound stubs run back to back, locally and for a remote token) and veil_sound.py adds
// the event: LOC_EVENT -> a Play action -> sound 159312186 -> media 279761503 in bank b2afe679127b4904, which matches load. The
// event's presence in the bank is content, not this tree: no content-pack-build step adds a bank event (the pack builder has no
// Wwise step), so until the published set carries it the teleport plays nothing (an event no loaded bank defines is silent; no
// sound bank was read here to confirm that, as in the DOT port's notes, combat/dot_field/dot_script_rules.h). That is the same
// pack condition the drone's death sound (kPointSoundEvent) has. The sound is one of the unconfirmed claims listed above; this
// port plays the event and ends at the bank entry.
//
// The mid-function bind rewire at 0x3725 is not ported: the stock setup_bindings calls 0x1800017e0 there (confirmed: listing
// 2993-2994, `callq 0x1800017e0`), and PLAN-v7 4.1 names no mechanism for a mid-function site. The callee's name, the explosion
// node's Bind (R15NETACTIVATEEXPLOSIONNODE::Bind), is Cat's and unconfirmed. Node classes are not transplanted: the effect calls
// the detonator script's own spawn and sound nodes, so nothing needs binding. Those calls need the detonator loaded; Cat's
// transplant does not, which Cat claims and this port does not confirm.
//
// ADR 0038: the teleport hook runs once per teleport node start (per event). The dispatch hook runs once per node the translocator
// script executes (per node transition, a handful per throw, never per frame). Its work when no token is held is one
// interrupt-time read and one compare; the detonator lookup and the spawn run only when a token is held. These frequencies are
// not measured (no live run).

#include <cstddef>
#include <cstdint>

#include "runtime/patch/ec_rules.h"

namespace nevr_combat::loc_script_rules {

inline constexpr std::uint64_t kScript = 0x9398a165c004a9c0ULL;  // the translocator script, 9398a165c004a9c0.dll
inline constexpr std::uint32_t kTeleportRva = 0x7040;            // FUN_180007040 (..0x7160)
inline constexpr std::uint32_t kDispatchRva = 0x5910;            // execute_single_node

// The stock bytes the hooks are written against (fix_loc_fx.py TELEPORT_OLD and DISPATCH_OLD, and the stock script's own bytes, read
// from its full disassembly at each rva): `mov r11,rsp; mov [r11+8],rbx; push rdi`, and `mov rax,[rcx+10h]; mov edx,0e039ee35h`.
// A script whose bytes differ is refused whole by the script hook table, with a Warning.
inline constexpr std::uint8_t kTeleportBytes[] = {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x08, 0x57};
inline constexpr std::uint8_t kDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x35, 0xee, 0x39, 0xe0};

// The teleport node's state (qword: 0 on its first run) and the byte that disables it. The values are the drone script's node
// context offsets (combat/drone/drone_script_rules.h kCtxState and kCtxDisabled), copied here so this header compiles on the host;
// the rules test pins them (loc_script_rules_test.cpp, LocScriptRulesPins.CellsNodeFieldsAndBurstAreTheStockOnes).
inline constexpr std::uint32_t kNodeState = 0x18;
inline constexpr std::uint32_t kNodeDisabled = 0xDB;

// The EC page cells (runtime/patch/ec_rules.h): the LOC token block and the LOC use counter, as echovr.exe RVAs.
inline constexpr std::uint32_t kTokenRva = nevr_ec::kPageRva + nevr_ec::kLocTok;    // 0x2104D20
inline constexpr std::uint32_t kCounterRva = nevr_ec::kPageRva + nevr_ec::kLocUse;  // 0x2104D40

// The token block's fields: +00 count (LONG), +08 expiry (interrupt time, 100 ns), +10 shown (LONG, +1 per token taken). The EC
// page is not in the stock listing, so these are tree claims, not stock facts: +00 and +08 are read in ec_rules.h's AddToken; +10
// "shown" is ec_rules.h's name for the cell, while veilnet.cpp's Shared struct names the same offset veils. Unconfirmed: the
// meaning of +10 (no stock or live source here).
inline constexpr std::uint32_t kTokenCount = 0x00;
inline constexpr std::uint32_t kTokenExpiry = 0x08;
inline constexpr std::uint32_t kTokenShown = 0x10;

// The stun field's burst: particle_renderer_wpn_combat_stun_field_pulse, with fix_loc_fx.py's defaults for the config keys. The fields are the
// spawn node's (combat/drone/drone_script_rules.h SpawnSpec: asset, particle life, size, seconds before the kill); the binding converts them to it.
struct SpawnValues {
    std::uint64_t asset;
    float life;
    float scale;
    float duration;
};
inline constexpr std::uint64_t kLocFxAsset = 0x4CE12AE42C1B6269ULL;
inline constexpr float kLocFxScale = 2.0f;
inline constexpr float kLocFxLife = 2.5f;
inline constexpr float kLocFxDuration = 2.5f;  // seconds; the effect is killed after it
inline constexpr SpawnValues kLocSpawn{kLocFxAsset, kLocFxLife, kLocFxScale, kLocFxDuration};

// The teleport's sound event, played through the detonator's PLAYSOUND node: LOC_EVENT in Cat's veil_sound.py (the FNV-1 id of
// "play_echocombat_translocate"; its Play action is 1031878165, its sound 159312186, its media 279761503, all in bank
// b2afe679127b4904). The id is his tool's input, not a stock fact; whether the published bank carries the event is content (the
// paragraph above).
inline constexpr std::uint32_t kLocSoundEvent = 2819690668U;

/// Whether a LOC token is held: the count is above 0 and `now` (interrupt time) is before the expiry.
inline bool TokenHeld(std::int32_t count, std::uint64_t expiry, std::uint64_t now) { return count > 0 && now < expiry; }

/// Whether a teleport node starts its effect: it is enabled and on its first run (state 0).
inline bool TeleportEffectDue(bool enabled, std::uint64_t state) { return enabled && state == 0; }

/// Whether a dispatched node runs the effect: a token is held and the detonator is present. A refused effect takes no token.
inline bool DispatchEffectDue(bool token_held, bool detonator_present) { return token_held && detonator_present; }

}  // namespace nevr_combat::loc_script_rules
