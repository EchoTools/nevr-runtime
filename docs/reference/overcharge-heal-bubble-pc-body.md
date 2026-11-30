# The PC facts of CR15NetHealBubbleCS::UpdateActiveHealBubble (0x140d6d1d0)

The PC body the binding `src/runtime/combat/bindings/update_active_heal_bubble.cpp` adapts. The Quest reconstruction is
`src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp`; the binding's install gate names each datum it needs
before the body can install. This file is that data's tracked home.

**Provenance.** Read by nr-two in ReVault (revault-mcp 0.1.0, commit 82ee365d) against `echovr.exe`, project `echovr`, image base
0x140000000 (RVA = VA - 0x140000000), on 2026-11-30; recorded in the work root's `nr-two/cone-evidence.md` (481 lines, read whole by
nr-three) and copied here so the facts have a tracked home. ReVault is reachable through the harness's MCP server `revault` (verified
by nr-three on 2026-11-30: `revault_orientation(project="echovr")` reported 1041 binaries and the server reading
`127.0.0.1:5432/revault`; a disassemble of 0x140d6d1d0 read the prologue below). A direct `psql -l` as the seat's user does not list
the database, so the server's connection sees it and the seat's shell does not. The rows were independently re-read by nr-four against
the same database (courier 20261130-112911-483655; work-root `nr-four/cone-gate-facts.md`, read whole here, read-only); the slot table,
the slot functions and the body pin below carry that second read, and the corrections it found are in place. Grades are the evidence's:
**FACT** = read in the disassembly or the bytes (VA given); **INFERENCE** = reasoned from the named basis; **NOT ESTABLISHED** = not
read.

Whole body: 1110 instructions, 0x140d6d1d0..0x140d6e652 (RET), extent 0x1483 = 5251 bytes (FACT); first 16 bytes
`48 8b c4 48 89 58 18 48 89 48 08 55 56 57 41 54` (FACT; agrees with the binding's `kPrologue` and size).

## Component virtuals (the Quest numbering is one slot higher)

nr-four read 48 bytes at each vtable+0x1c8 for the four classes (FACT; the vtables are CR15NetDamageableCS 0x141ca5f58 at 0x141ca6120,
CR15NetHealBubbleCS 0x141cad130 at 0x141cad2f8, CR15NetHealBubbleTargetCS 0x141cad458 at 0x141cad620, CR15NetPropertyModifiersCS
0x141ca4a48 at 0x141ca4c10). All four agree at +0x1d8..+0x1f0; +0x1c8 and +0x1d0 split by class:

| PC slot | Quest (the body's class) | DamageableCS | the other three | Function |
|---|---|---|---|---|
| +0x1c8 | +0x1d0 | 0x140331990 | 0x1403319d0 | IsComponentValid; 0x140331990's body re-read (+0xd0 table, +0xf8/+0xfa bounds); 0x1403319d0 identity not re-read |
| +0x1d0 | +0x1d8 | 0x1402d51a0 | 0x1402d51e0 | ComponentGUID; pointers FACT, the two functions' identities not re-read |
| +0x1d8 | +0x1e0 | 0x1402d5250 | same | ComponentID: calls the object's +0x1d0 and copies 16 bytes at GUID+0x8 (FACT) |
| +0x1e0 | +0x1e8 | 0x1402d52b0 | same | ComponentOwner: RCX=this, RDX=out, R8D=handle; calls +0x1d0 and writes the 8-byte SActor (FACT) |
| +0x1e8 | +0x1f0 | 0x1402d52e0 | same | ComponentOwnerGUID: calls +0x1d0 and writes 16 bytes (FACT) |
| +0x1f0 | +0x1f8 | 0x1402d5280 | same | ComponentName: calls +0x1d0 and returns the 8 bytes at GUID+0x10 (FACT) |

The body's slot reads (FACT for the bytes; a CORRECTION to the earlier wording, which called them call sites): 0x140d6d350 `CALL
[RAX+0x1e0]` (ComponentOwner) is the only direct call; 0x140d6d8ac `MOV R15,[RAX+0x1e8]` with the call at 0x140d6d8cb `CALL R15`
(ComponentOwnerGUID, target); 0x140d6d92b, 0x140d6db40, 0x140d6dbcd and 0x140d6dc19 load `[RAX+0x1c8]` (IsComponentValid on the other
bubble, modifiers, damageable, target) and 0x140d6dddc loads `[RCX+0x1d0]` (ComponentGUID, this); each load feeds a register call later.

**ABI note (FACT at the sites; the bridge is the adapter's).** Every PC member call returning a struct passes RCX=this, RDX=hidden
return pointer, R8D=handle and returns the pointer in RAX, even for the 8-byte SActor and the 4-byte SR15NetUserId. The body does not
call these functions directly: each goes through the binding's adapter, which the body calls with MinGW's own convention and which
calls the PC function with the shape above (an explicit out pointer). So the hidden-return convention is the adapter's to supply, and
the body's own convention never reaches the game.

## Callees and data (the binding's `kUnestablishedCallees` groups)

| Group | Callee / datum | PC VA | Shape at the call site (Win64) | Grade |
|---|---|---|---|---|
| 2 | CncaGameSpace::GameSpaceMT | 0x1404f3700 | RCX=gs, RDX=gamespace id; ret RAX | FACT |
| 2 | CncaGameSpace::StaticRaycastOccluded | 0x1405139d0 | RCX=gs, RDX=&a, R8=&b; ret EAX | FACT |
| 2 | CncaGameSpace::SendEventGlobal | 0x1405100a0 | RCX=gs, RDX=symbol value, R8=&event, R9D=0x10, [RSP+0x20]=-1, [RSP+0x28]=1 | FACT |
| 3 | CR15Game::NetGameMT | 0x140113a90 | RCX=game; ret `[game+0x8518]` | FACT |
| 3 | CR15NetGame::UserIdFromNetId | 0x1401c9520 | RCX=net, RDX=ret* (u32), R8=netid | FACT shape |
| 4 | CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam | 0x140cde8d0 | RCX=&table, EDX=teamid, R8=gs, R9=cd.targetcomponent | FACT |
| 5 | Find<CTeamCS> | 0x14016a830 | RCX=&handle, RDX=gs, R8=SActor by value, R9=-1 | FACT |
| 5 | Find<CR15NetActorCS> ctor | 0x140c8de80 | RCX=&handle, RDX=gs, R8=&guid, R9=-1 | FACT shape, type INFERENCE |
| 5 | Find<CR15NetDamageableCS> | 0x140cdd810 | RCX=&handle, RDX=gs, R8=&guid, R9=-1 | FACT shape, type INFERENCE |
| 5 | Find<CR15NetHealBubbleTargetCS> | 0x140ce0090 | RCX=&handle, RDX=gs, R8=SActor, R9=component | FACT shape, type INFERENCE |
| 5 | Find<CR15NetPropertyModifiersCS> | 0x140cdd940 | RCX=&handle, RDX=gs, R8=SActor, R9=-1 | FACT shape, type INFERENCE |
| 5 | Find<CR15NetActorCS> | 0x140cdd760 | RCX=&handle, RDX=gs, R8=SActor, R9=-1 | FACT shape, type INFERENCE |
| 5 | Find<CR15NetHealBubbleCS> ctor | 0x140c8e290 | RCX=&handle, RDX=gs, R8=&guid, R9=-1 | FACT shape, type INFERENCE |
| 5 | CComponentHandle::RefreshCache | 0x14011c8a0 | RCX=&handle (0x50 bytes; system +0x40, handle +0x48) | FACT shape |
| 6 | SetTargetOutsideBubble | 0x140d49080 | RCX=this, EDX=handle, R8=&handle copy | FACT shape |
| 6 | SetTargetInsideBubble | inlined | 0x140d6dd82..0x140d6de74: handle copies, find-or-insert 0x140ce13b0, position/self writes into CI+0x58+i*0x60+0x50/+0x5c, ComponentGUID, target setter 0x140d46330 | FACT |
| 6 | AddCurrentShieldMT | 0x140cc46f0 | RCX=damageable, EDX=handle, XMM2=amount, R9D=bubble user id; queues when [cs+0x80]+0x368==0 | FACT |
| 6 | AddCurrentShield | 0x140ca6b90 | RCX=cs, EDX=handle, XMM2=amount, R9D=healer | FACT shape |
| 6 | CR15NetPropertyModifiersCS::Value | 0x140d8ab80 | RCX=cs, EDX=handle, R8=kHealModifier value, XMM3=1.0f; ret XMM0 | FACT shape |
| 6 | kHealModifier ("Heal Mod") | 0x1420d39d8 ← 0x141ca3478 | value 0x3ee8951b69f28b62 | FACT |
| 7 | CPhysicsCS::PrimaryBody | 0x14044cc40 | RCX=cs, RDX=ret* (0x18), R8D=handle | FACT shape |
| 7 | CPhTarget::ResolveBody | 0x140638830 | RCX=target*; ret RAX=body or 0 | FACT shape |
| 7 | ActorTransform | 0x140d5fe40 | RCX=damageable, RDX=ret* CTransfQ, R8D=handle | FACT |
| 7 | ComputeLocalToWorldTransfQ | 0x1403c4470 | RCX=[cs+0x138], RDX=ret*, R8=hxform | INFERENCE |
| 8 | Balance Boolean | 0x140ce4350 | RCX=[0x1420d3768], RDX=[flag], R8D=0; ret EAX | FACT |
| 8 | Balance Json lookup | 0x140d0b170 | inside 0x140ce4350; prologue not read | FACT body |
| 8 | CJson::Boolean | 0x1405ee990 | tail of 0x140ce4350 | INFERENCE |
| 8 | settings key `mp_weapon_settings` | 0x1420d3768 ← 0x1416e1fb0 | 0x11a8523ed4724ca7 | FACT |
| 8 | occlusion flags b1..b4 | 0x1420d3a30, 0x1420d3828, 0x1420d37a0, 0x1420d3960 | 0xb63a88f5022867ba, 0xb63a88f5082262a7, 0x6275f7f360d5455c, 0x6275f7f36adf4041 | FACT |
| 9 | stacking switch | 0x1416cbda0 | file value 0 (runtime write NOT ESTABLISHED) | FACT file |
| 9 | SR15NetUserId::kInvalid | 0x141ffcea0 | 0xffffffff | FACT |
| 9 | healed event symbol | 0x1416d9ee8 (via 0x1416d9eef & ~7) | 0x9fe9183334399f50 | FACT |
| 9 | stopped-healing event symbol | 0x1416d9f18 | 0xcbc52c1745f0d32a | FACT |
| 9 | deferred queue | in 0x140cc46f0 | [cs+0x80]+0x338 buffer, +0x358 cursor, +0x180 registration; 0x28-byte functor {invoke, object, method, handle, amount, healer} | FACT |
| 11 | calls per frame | — | — | NOT ESTABLISHED (needs a run) |

The six Find entry points the body uses load a `CSymbol64` from a global (`LEA ...; AND -8; MOV`) rather than a string: Team is
confirmed (0x1416d7600 = csymbol.Hash("Team") = 0xc8c33e482e761fbd), and the five non-team globals hold
0x1416d7058 = 0xcfb89f03903773da (0x140c8de80 and 0x140cdd760), 0x1416d9a58 = 0xc9dc08cfc2f5920f (0x140cdd810),
0x141c46b50 = 0xfe890df455e0f3f8 (0x140ce0090) and 0x1416d7078 = 0x81bd4a38d5636ad5 (0x140cdd940); 0x140c8e290's type-specific find
was not reached. A candidate-name set (Team, Actor, Damageable, HealBubble, HealBubbleTarget, PropertyModifiers and class-name
variants) matched none, so the five types stay **NOT ESTABLISHED** (FACT for the shapes and the loaded values; the type binding remains
the adapter's inference). The four prologues the table above called unread are now read (bytes and first instruction boundaries in
nr-four's report); the 8-byte prefixes are byte prefixes, not eight bytes of whole instructions (first boundaries 0x140d0b177,
0x1405ee992/996, 0x1404b4344, 0x1403c4472/476).

## Layouts and arithmetic

Every data offset the Quest body reads is SAME on PC (the evidence's section 3 table: the CI, CS, tables, handles, CTransfQ, events),
except: the game space's deferred queue (Quest +0x170; PC +0x338/+0x358/+0x180), the balance statics (PC separate globals, not the
merged block), `NetGameMT` (PC is a load from +0x8518), and the queued functor (0x28 bytes with an 8-byte method pointer). The
sequence the body performs is the same; the PC body associates `healamt * (dt / dur)` and lerps `(1-t)*min + t` where the
reconstruction writes `healamt*dt/dur` and `min - t*min + t` (INFERENCE: different float rounding).

## Not established

- The component-type symbols of the five non-team Find entry points: their globals hold `CSymbol64` hashes (values above) and the
  candidate-name set did not match; the type binding stays the adapter's inference. Team is FACT.
- The identities graded INFERENCE: PrimaryBody, ResolveBody, RefreshCache, UserIdFromNetId, Value, SetTargetOutsideBubble,
  AddCurrentShield, CJson::Boolean, CJsonConfigCS::Json, ComputeLocalToWorldTransfQ, 0x140ce13b0, 0x140d46330. The slot functions
  0x1402d52b0/0x1402d52e0/0x1402d5250/0x1402d5280 are read (above); 0x1403319d0, 0x1402d51a0 and 0x1402d51e0 were not re-read.
- The PE section characteristics of 0x1416cbda0, 0x141ca3bf8 and 0x141ccfb90: ReVault exposes no section flags for this binary and
  read_memory refuses 0x140000000, so whether those sections are writable at run time is not established.
- The runtime values of the stacking switch and the bubble-actor handle name (file values read).
- The ADR 0038 calls per frame of 0x140d6d1d0 (needs a run; ADR 0051 rule 5 debt at install).

## Reproduction

The evidence's section 6 records every `revault` call (disassemble, read_memory, xrefs, search_instructions, resolve_virtual_call,
vtable, class_hierarchy) with its VAs; nr-four's work-root `cone-gate-facts.md` records the re-read (the 48 bytes at each vtable+0x1c8,
the slot function disassemblies, the four prologues, the Find global reads and the body pin) with its commands. ReVault is reachable
through the MCP server `revault`. The binding's constants
(kPrologue, kUpdateActiveHealBubbleSize 5251, kRadiusTestCaveRva 0xd6dcc6, FindAllTargetsOfTeam 0x140cde8d0, StaticRaycastOccluded
0x1405139d0, SendEventGlobal 0x1405100a0) agree with the reads (FACT).
