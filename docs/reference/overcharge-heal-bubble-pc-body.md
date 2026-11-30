# The PC facts of CR15NetHealBubbleCS::UpdateActiveHealBubble (0x140d6d1d0)

The PC body the binding `src/runtime/combat/bindings/update_active_heal_bubble.cpp` adapts. The Quest reconstruction is
`src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp`; its install gate passes because every datum below is read, and
the install (`heal_server_install.cpp`) checks the live prologue and the stacking switch's word before it attaches the detour. This file
is that data's tracked home.

**Provenance.** Read in ReVault (revault-mcp 0.1.0, commit 82ee365d) against `echovr.exe`, project `echovr`, image base
0x140000000 (RVA = VA - 0x140000000). The slot table, the slot functions, the four prologues and the body pin below carry a second,
independent and read-only read against the same server. ReVault is reachable through the harness's MCP server `revault`
(`revault_orientation(project="echovr")` reports 1041 binaries; the server reads `127.0.0.1:5432/revault`). Grades are: **FACT** =
read in the disassembly or the bytes (VA given); **INFERENCE** = reasoned from the named basis; **NOT ESTABLISHED** = not read.

Whole body: 1110 instructions, 0x140d6d1d0..0x140d6e652 (RET), extent 0x1483 = 5251 bytes (FACT); first 16 bytes
`48 8b c4 48 89 58 18 48 89 48 08 55 56 57 41 54` (FACT; agrees with the binding's `kPrologue` and size).

## Component virtuals (the Quest numbering is one slot higher)

A second independent read took 48 bytes at each vtable+0x1c8 for the four classes (FACT; the vtables are CR15NetDamageableCS 0x141ca5f58 at 0x141ca6120,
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

The body's slot reads (FACT for the bytes): 0x140d6d350 `CALL [RAX+0x1e0]` (ComponentOwner) is the only direct call; 0x140d6d8ac
`MOV R15,[RAX+0x1e8]` with the call at 0x140d6d8cb `CALL R15` (ComponentOwnerGUID, target); 0x140d6d92b, 0x140d6db40, 0x140d6dbcd and
0x140d6dc19 load `[RAX+0x1c8]` (IsComponentValid on the other bubble, modifiers, damageable, target) and 0x140d6dddc loads
`[RCX+0x1d0]` (ComponentGUID, this); each load feeds a register call later.

**ABI note (FACT at the sites; the bridge is the adapter's).** Every PC member call returning a struct passes RCX=this and RDX=hidden
return pointer and returns the pointer in RAX, even for the 8-byte SActor and the 4-byte SR15NetUserId. The argument after the return
pointer is the call's own: at the component-virtual sites it is the handle in R8D (e.g. 0x140d6d340 `44 8b c6` before `CALL
[RAX+0x1e0]`), while the two UserIdFromNetId sites pass the net id in R8 (`MOV R8,[RAX+RDX*8+0x8]` at the argument setup 0x140d6d4e8 and
0x140d6dae8; the CALL opcodes are 0x140d6d51f and 0x140d6db12), which is what the row below says. The body does not call these functions directly: each goes through the binding's adapter, which the
body calls with MinGW's own convention and which calls the PC function with the shape above (an explicit out pointer). So the
hidden-return convention is the adapter's to supply, and the body's own convention never reaches the game.

## Callees and data (the binding's reads; the groups are the gate's closed entries)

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

The six Find entry points load a `CSymbol64` hash rather than a string. The repository's symbol cache
(`src/runtime/log/symcache_data.cpp`) records each hash's name, which names the six component types:

| Entry point | Call site | Hash (global) | Name (symbol cache) |
|---|---|---|---|
| 0x14016a830 | 0x140d6d4b8 region (Team) | 0x1416d7600 = 0xc8c33e482e761fbd | `team` |
| 0x140c8de80 (by-GUID ctor) | 0x140d6d4b8 | 0x1416d7058 = 0xcfb89f03903773da | `R14NetActor` |
| 0x140cdd760 | 0x140d6daaa | 0x1416d7058 = 0xcfb89f03903773da | `R14NetActor` |
| 0x140cdd810 | 0x140d6d67b | 0x1416d9a58 = 0xc9dc08cfc2f5920f | `R14NetDamageable` |
| 0x140ce0090 | 0x140d6d776 | 0x141c46b50 = 0xfe890df455e0f3f8 | `R14NetHealBubbleTarget` |
| 0x140cdd940 | 0x140d6d846 | 0x1416d7078 = 0x81bd4a38d5636ad5 | `R15NetPropertyModifiers` |
| 0x140c8e290 (by-GUID ctor) | 0x140d6d8e2 | (its global was not read) | `R14NetHealBubble` = 0xb1fda2a83f3debd1 (the type exists; the ctor's hash is the inference) |

The hash-to-name pairs are FACT (the cache's rows and the globals read); the class binding follows the body's parameter type. The
earlier candidate-name set matched none because it did not include the cache's prefixed forms. The four prologues are read; the
8-byte prefixes are byte prefixes, not eight bytes of whole instructions (first boundaries 0x140d0b177, 0x1405ee992/996,
0x1404b4344, 0x1403c4472/476).

Every callee's first 16 bytes were read at its VA (ReVault `read_memory`) and are pinned in the binding's `kPcCallees`; the install
compares them with the live bytes and keeps an address only when they match, so a build whose function bytes differ leaves the body off
rather than calling an address it has not seen. Two of the pins are equal byte for byte (the two by-actor component `Find`s), so a pin
shows a function's entry, not which of two twins it is: the VA is the identity.

### SetTargetInsideBubble's inlined sequence (0x140d6dd82..0x140d6de79)

The body's `SetTargetInsideBubble` call is inlined; the bytes and their decode (read at 0x140d6dd82, 250 bytes; objdump
-mi386:x86-64) give the sequence the binding's adapter must reproduce:

| Step | Instruction (VA) | Effect |
|---|---|---|
| 1 | 0x140d6dd82 `LEA RCX,[RBP+0x390]; CALL 0x1402902e0`; 0x140d6dd94 `LEA RCX,[RBP+0x340]; MOV RDX,RAX; CALL 0x1402902e0` | copies the target handle twice (the copy helper returns the destination; the second copies the first) |
| 2 | 0x140d6dda8 `CALL 0x140ce13b0` (RCX=this, EDX=bubble handle, R8=copy) | find-or-insert the target in the bubble's list; returns the entry index in RAX, and `-1` skips the rest (`JE 0x140d6de84`) |
| 3 | 0x140d6ddc6 `MOVZX EDI,WORD[RCX+RDX*4]` (RCX=[this+0xc8]) | the data index from the handle map |
| 4 | 0x140d6ddd2..0x140d6ddf0: RAX=[RBP+0x4a0] (this), RCX=[RAX], R9=[RCX+0x1d0], R8D=handle, RDX=[RBP+0x2c0], CALL R9 | the bubble's ComponentGUID through the PC vtable slot +0x1d0 |
| 5 | 0x140d6ddf3/0x140d6de02 `CALL 0x14011c8a0` (RCX=copy) | RefreshCache on the target handle; then the target system at [copy+0x40] and its handle at [copy+0x48] |
| 6 | 0x140d6de1f `SHL R8,0x5` on `(index + 18*dataIndex)*3` | the record is at `[this+0xf8] + 0x6c0*dataIndex + 0x60*index` |
| 7 | 0x140d6de28 `MOVSD [R8+R12+0xa8], XMM0`; 0x140d6de32 `MOV [R8+R12+0xb0], R9D`; 0x140d6de39 `MOV [R8+R12+0xb4], EAX` | the 12-byte position in the target's +0x50..+0x5b (+0xa8 x/y, +0xb0 z) and the self flag at +0x5c (+0xb4); the packet's CONFIRMED layout |
| 8 | 0x140d6de42..0x140d6de74: copy the 24-byte GUID to [RBP+0x1f0]; R9D=1; R8=&[RBP+0x1f0]; RCX=[R13+0x40]; CALL 0x140d46330 | the target system's entered-bubble setter (system, GUID*, 1) |

The copy helper 0x1402902e0 and the find-or-insert 0x140ce13b0 are game functions; the first takes the destination in RCX and the
source in RDX and returns the destination; the second takes this, the bubble handle and the copied handle and returns the entry index.
The owner's reconstruction packet (UpdateActiveHealBubble-RECONSTRUCT) confirms the layouts from the listing:
`map = *(this+0xc8)`, `base = this+0xf8`, the 0x6c0 entry at `base + idx*0x6c0`, the 0x160 target record at `base + idx*0x160`
(0x20-byte slots from +0x10, count +0x140), the entry's 60-byte target list at +0x58 with its count at +0x658, and the entry's
+0x660 dirty flag. The setter 0x140d46330 is the INSIDE path (Quest `SetTargetInsideBubble`; the call passes the target system from the
target handle's +0x40, the target handle from +0x48 in EDX, the identity in R8 and 1 in R9D).

## Layouts and arithmetic

The body's data offsets are the Quest reads in its comments; their PC equivalence is **INFERENCE** (the rows above cover the slots,
the callees' shapes, the prologues and the pin, not a row-by-row offset comparison). The known differences are the game space's deferred
queue (Quest +0x170; PC +0x338/+0x358/+0x180), the balance statics (PC separate globals, not the merged block), `NetGameMT` (PC is a
load from +0x8518) and the queued functor (0x28 bytes with an 8-byte method pointer) — INFERENCE from the same comparison. The
sequence the body performs is the same; the PC body associates `healamt * (dt / dur)` and lerps `(1-t)*min + t` where the
reconstruction writes `healamt*dt/dur` and `min - t*min + t` (INFERENCE: different float rounding).

## Not established

- The 0x140c8e290 by-GUID ctor's hash: the symbol cache names `R14NetHealBubble` (0xb1fda2a83f3debd1), but the ctor's global was not
  read; the binding to that type is the inference.
- Whether the body runs with the game space's mainthread flag ([game space+0x368]) at 0, which decides whether its deferred-queue path is
  reachable: the call chain (0x140d6d1d0 at 0x140d66564 inside the per-component loop FUN_140d66310, no measured caller) and the
  queue/direct branch at 0x140cc4714 (`CMP [RBP+0x368],0; JBE queue; CALL 0x140ca6b90`) are FACT, the flag's value at the body's call
  is not. The binding's queue stand-in drops a heal the body queues there and counts it, and the combat frame logs a rise
  (`heal queued off the main thread dropped`), so a run settles the question (the binding's debt row; no live run has taken it).
- Whether `Loadout_ResolveDataFromId` (0x1404f37a0), which the `Find<CR15NetActorCS>` ctor (0x140c8de80) calls before 0x140cdd760 at the
  `hbubbleactor` site (0x140d6d4b8), returns the game space itself when it is given the space's own id. The binding routes that site through
  the inner Find (0x140cdd760) with `m_gamespace` and neither pins nor calls the ctor, which is equivalent only if that resolve is the
  identity; if it is not, the bubble actor handle (and so `bubbleuserid`) can differ.
- The identities graded INFERENCE: PrimaryBody, ResolveBody, RefreshCache, UserIdFromNetId, Value, SetTargetOutsideBubble,
  AddCurrentShield, CJson::Boolean, CJsonConfigCS::Json, ComputeLocalToWorldTransfQ, 0x140ce13b0, 0x140d46330. The slot functions
  0x1402d52b0/0x1402d52e0/0x1402d5250/0x1402d5280 are read (above); 0x1403319d0, 0x1402d51a0 and 0x1402d51e0 are not read.
- The PE section characteristics of 0x1416cbda0, 0x141ca3bf8 and 0x141ccfb90: ReVault exposes no section flags for this binary and
  read_memory refuses 0x140000000, so whether those sections are writable at run time is not established.
- The runtime value of the stacking switch: the file value is 0, and the install reads the live word at 0x1416cbda0 and refuses the body
  when it is not 0 (the body would run the non-default stacking path as 0). Whether the game ever writes it is not established; a refusal's
  line names the word it read. The bubble-actor handle name's file value is read.
- The ADR 0038 calls per frame of 0x140d6d1d0: not measured (it needs a run); the binding's debt row records it and owes the measurement.

## Reproduction

The rows used `revault_disassemble`, `revault_read_memory`, `revault_vtable`, `revault_function` and `revault_xrefs` with the VAs
above; a re-read needs the MCP server `revault`. The binding's constants (kPrologue, kUpdateActiveHealBubbleSize 5251,
kRadiusTestCaveRva 0xd6dcc6, FindAllTargetsOfTeam 0x140cde8d0, StaticRaycastOccluded 0x1405139d0, SendEventGlobal 0x1405100a0) agree
with the reads (FACT).
