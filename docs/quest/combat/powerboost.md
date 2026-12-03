# POWER BOOST, the client half (rows R53, R55, R56)

> **Not installed in this build.** The combat install table (`src/quest/combat/combat_install.cpp`) has no row for `powerboost`, nothing calls
> `powerboost::Install`, and no `config.yaml` key turns it on. The sources, tests and this document describe the module as written, not what a
> build runs.

Files: `src/quest/combat/powerboost.{h,cpp}`, `src/runtime/patch/powerboost_rules.h` (the cone, shared with PC and tested on PC by
`src/runtime/tests/test_powerboost_rules.cpp`), `src/quest/combat/powerboost_core.h` (the link line's filter),
`src/quest/combat/powerboost_targets.h`, `src/quest/combat/powerboost_thunk.inc`, `src/quest/combat/check/powerboost.sh` and
`powerboost_thunk.want`, `src/quest/combat/mutants.d/powerboost.sh`, `src/quest/tests/powerboost_test.cpp`, `src/quest/tests/pb_thunk_qemu.cpp`.

The module logs the heal bubble's link calls and applies POWER BOOST's aiming cone to them. It reads no heal amount, swallows nothing and
sends nothing.

## Link messages

The cone's verdict changes what the game links on this headset only. `ConeDecide` also says when a change should be told to the server
(`send`), and the module has no sender for it: the Quest has no counterpart of PC's typed `OverchargeLink` message (`src/combat/overcharge`),
and the heal-amount markers EchoCombat's script patch carried (a heal of 1,000,000 or more: use, link, unlink) are decoded and sent by neither
platform (`powerboost_rules.h` holds no marker band). The heal-marker words (R51 `CR15NetDamageableHealNode::Enter`, R52
`CR15NetDamageableCS::Heal` and its GLOB_DAT word, R54 `CR15NetDamageableCS::DamageFromClient`) are not pinned and not hooked; a marker amount
that reaches the headset is the game's heal. `powerboost_test.cpp` builds those words into its image and checks that no stage changes one and
that a marker amount reaches Heal as it was sent.

## Switch and default

The stage is `Install`'s argument: `1` or `2` installs that stage (`kDefaultStage` is 2); `0` and anything else installs nothing.

| stage | what is installed | what it does |
| --- | --- | --- |
| 1 | SetTargetInsideBubble (JUMP_SLOT) | records what the link call is given; every call goes on untouched |
| 2 | and ResolveBody's JUMP_SLOT (an assembly entry) | a target outside the owner's +z cone gets a far stand-in body, so the game leaves it unlinked |

Stage 2 needs `ResolveBody` and `PrimaryBody` at their pins and UpdateActiveHealBubble's call site holding the `bl`; when not, stage 1 stays, with
an Error (`combat_powerboost_fns` or `combat_powerboost_cone_off`). A link word that does not hold SetTargetInsideBubble refuses the install
(`hook_failed`), with an Error.

## Rows

ELF vaddrs of the store libr15 (`readelf -rW`; the disassembly's address is the ELF address plus 0x100000). `got_pinned_test` checks each.

| row | function | word | callers (llvm-objdump of the store libr15) |
| --- | --- | --- | --- |
| R53 | `CR15NetHealBubbleCS::SetTargetInsideBubble` | JUMP_SLOT 0x36d7d08 -> 0x2158954 | one: `UpdateActiveHealBubble` (0x2157b98) |
| R55 | `CPhTarget::ResolveBody` | JUMP_SLOT 0x36ca098 -> 0x19a27ac | 771 `bl` to its PLT stub 0xee5360 |
| R56 | UpdateActiveHealBubble's per-target `bl 0xee5360` | code word 0x97b63672 at 0x2157998 | not patched: the entry recognises its return address, base + 0x215799c |

`CPhysicsCS::PrimaryBody` (JUMP_SLOT 0x36f6110 -> 0x1677d34) is called by the cone, not hooked.

Every hook goes through the hook manager: one CallbackThunk installed with `InstallThunk`, and ResolveBody's assembly entry installed with
`InstallAsmEntry`. Each slot must hold the function at its pin; a slot another hook took first is refused.

## The assembly entry

`powerboost_thunk.inc`: a top-level `asm()` block with CFI (callback_thunk.h rule 7), 17 instructions. It reads the call-site word
`nevr_combat_pb_cone_ret` and the next word `nevr_combat_pb_next` (the manager's) with `adrp` / `add :lo12:` / `ldar` at every call. A call
whose return address is not the cone's goes on with `br x16`, every argument register, x30 and sp as the caller left them (10 instructions:
`bti`, two `adrp`/`add`/`ldar`, `cmp`, `b.eq`, `br`). The cone's call gets a frame and runs the continuation
`nevr_combat_pb_cone_at(x0 = the CPhTarget*, x1 = UpdateActiveHealBubble's sp, x2 = its x24)`, which calls the next word for the body (an
acquire load) and returns the body or the stand-in. The entry stays the newest hook on its slot: a later handler is refused (`slot_held_by_entry`).

`check/powerboost.sh` (run by `just test-quest-combat powerboost`) reads the entry in the arm64 object `just build-quest-combat-checks` builds with the NDK, requires exactly the listing in
`powerboost_thunk.want`, follows each `cmp x30, <r>` and `br <r>` of the entry and the continuation's first `blr` back to the instruction that set
the register and requires `ldar` or `ldapr`, checks that the sentinel's object carries the same text, and runs `pb_thunk_qemu` under
`qemu-aarch64`: an ordinary call reaches the next function with x0, x1, x2, x30 and the callee-saved registers intact; the armed call reaches the
continuation with the target, the caller's sp and x24; a return address one instruction off is an ordinary call.

## The rules

`powerboost_rules.h` holds the cone both ports run, from EchoCombat v2.0.0's `plugin/powerboost.cpp`. The angle in a bubble's
radius names POWER BOOST's bubble at 1..180 degrees and MEDIGUN's at 501..590; the Quest has no MEDIGUN and leaves that bubble, and any other, to the
game's own radius check, as it does a radius that is not finite.

## Arena

The combat APKs also play Echo Arena, and the module is installed in both. It acts only while a combat map or the combat lobby is
loaded and no Echo Arena level is: the game tick asks the combat level answer (`combat_scope.h`) once every 32 frames (and when the CR15Game
changes), one `LastLook()` record judged by `InCombatOrLobby(look)`, and keeps the answer in an atomic. Before a tick has seen a look the answer is "not combat". Outside that scope every wrapper only calls the game's function, the entry's
continuation returns ResolveBody's own body, and nothing is logged or filtered. The module reads the scope row's answer, and its install refuses with `scope_not_live` when the answer
cannot change. `combat_powerboost_scope` names the look's class as `kind` (`combat_scope.h` `LookClassName`: `combat_or_lobby`, `echo_arena`,
`other`, `no_look`, `stale`) and its `level`. The scope's `Refresh` makes a look at most once every `kLookEveryMs` (250 ms). POWER BOOST asks the look once every
`kScopeEveryFrames` (32) frames of one game (about 444 ms at 72 Hz), and at once when the game pointer is new. Each ask reads the scope's last
look, which can be up to `kLookEveryMs` old, so a change of the game reaches POWER BOOST's answer after up to 250 ms (the look) plus up to 32
frames (the ask).

The freshness test (`kStaleAfterMs`, 1 s) is made at call time (`src/quest/combat/README.md` rule 9). Each wrapper tests the atomic the last ask
stored (one load: the arena path), and the in-scope body (`LinkAct`) and the cone's continuation then start
with `scope::LookIsFresh()`. The atomic is not re-judged while the game tick is stopped, so it can still say combat; the bodies' test passes every
call on once the look is older than a second. The "stopped tick" block of `powerboost_test.cpp` pins this: 60 s on the scope's clock with no tick
leaves the atomic in scope, and the link wrapper only passes its call on, nothing is counted or logged, and the
cone returns ResolveBody's own body; the next frame after the tick is back acts again. POWER BOOST writes no line in that gap; the first look after
the tick is back writes the scope's `combat_scope_stale` warning, when the last look was a combat class. In scope that test costs each call one clock
read (CLOCK_MONOTONIC through the vDSO, no system call: 31 to 38 ns on the x86 host, three runs of a scratch loop of 10,000,000 `LookIsFresh()`
calls on a machine with builds running, not committed). The link wrapper runs per bubble target and update,
so the added time per frame is that rate times about 38 ns: ADR 0038's 10 us a hook is reached only above about 260 calls a frame (not measured on a
headset). The arena path reads no clock: the arena block counts the scope's clock reads and wants zero.

## Lines

The `combat_powerboost_*` events in `powerboost.h`. The install line names the stage that is on, the stage asked for and the consequence; a
refused hook is an Error with its GotStatus; the per-kind caps (links 160, cone 240 at most twice a second, scope changes 64) are announced once by a `combat_powerboost_capped` line.

## Headset row (owed)

On a combat APK, in a combat match, with someone using POWER BOOST: `combat_powerboost_install` with `"stage":2`;
`combat_powerboost_scope` with `"in_combat":1`; `combat_powerboost_link` lines for the bubble's targets; and `combat_powerboost_cone` lines with
`LINK` / `no`. In an arena match on the same APK: `combat_powerboost_scope` with
`"in_combat":0` and none of the acting lines.

## What the tests do not show

The entry inside the game; the byte layout of the game's body and bubble record (+0x8f8 position, +0xbd0 quaternion, record +0 / +8 / +0x38,
frame +0xe8 / +0xa0), which are the reference build's and not decoded independently; how often ResolveBody runs per frame on a headset.
