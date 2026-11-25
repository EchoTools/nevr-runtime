---
# atwd read contract
read: whole
read_via: cat docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md
audience: all
---

# ADR 0051: no socket hooks, no loading on the network thread, hot paths reconstructed, one implementation, and departures written as debt

Status: accepted. Applies to the runtime, the Quest sentinel and its combat modules, the shared combat core under
`src/combat/`, and every plugin, on PC and Quest. Builds on ADR 0034 (one hook manager per process), ADR 0039 (one owner
per game behaviour), ADR 0046 (combat is part of the Quest runtime) and ADR 0050 (the combat message schema). Amends ADR
0038 decision 3 and supersedes, for a hot function, its wrapper hook and its checked byte patch as hot-path forms and
decision 1's default (rule 3 below); amends ADR 0046 rule 1 (rule 4 below).
Records as a decision one rule AGENTS.md states in prose, "Project" (one implementation for PC and Quest), and adds
rule 5's written debt to rule 6 of "How an agent works here" and to "Decide two-way doors".

## Context

Five rules bind the work in this tree and are written in no ADR, so a review, an audit or a new agent cannot cite them by
a section of the repository. The standards audit (`tools/cmd/standards-audit/catalog.go`) holds two of them as kind
`ruling`, `ruling:no-socket-hooks` and `ruling:no-outside-channel`, with the section text "no ADR yet (#2817)".

**Socket hooks and a channel of our own.** The PC EchoCombat port hooks the game's socket functions: `Install` in
`src/runtime/combat/veilnet.cpp` attaches `Hooked_sendto` and `Hooked_recvfrom` over `Real_sendto` and `Real_recvfrom`
with Detours. On Quest, `InstallAt` in `src/quest/combat/ec.cpp` installs thunks on libr15's `recvfrom` and `sendto`
JUMP_SLOT entries (`kRecvfromSymbol` and `kSendtoSymbol` in `src/quest/combat/ec_targets.h`), both or none. Through them
EchoCombat runs a network of its own on the game's socket: 16-byte datagrams with two magics, a type byte and an id
(`Packet` in `src/runtime/patch/ec_rules.h`), which `Hooked_recvfrom` takes out before the game reads its socket. Both
platforms also read another module's log text as data: `HookSelectionLogs` in `src/runtime/combat/veilnet.cpp` detours
the platform modules' profile loggers, and `src/quest/combat/ec.h` hooks the WriteLogV slots of libr15, libpnsovr.so and
libpnsrad.so, to learn the selected tac mod from the "[NSUSER] sent profile update" line. The game's own carrier for a
message between a server and its clients is its broadcaster: the host's typed messages (`EncodeTyped` and `DecodeTyped`
in `src/runtime/compat/peer_message_rules.h`, the plugin surface in `sdk/include/nevr/broadcast.h`), and ADR 0050 fixes
the fifteen typed messages that replace EchoCombat's datagrams. No ADR or standard forbids a socket hook:
`git grep -n -i -E 'sendto|recvfrom' -- docs/adr AGENTS.md docs/standards` finds ADR 0050's consequence that names the
hooks and the `SendToLogin` lines of ADR 0003 and ADR 0020, none of them a rule on socket hooks.

**Work on the network thread.** The receive hooks run our work on the thread that received the datagram. On PC,
`Hooked_recvfrom` calls `ApplyClassic`, `ApplyChassisRule`, `ApplyPause`, `ApplyPayload`, `RefreshStations` and, for each
EchoCombat datagram, `Handle` before it returns to the game. On Quest, `src/quest/combat/ec.h` names `OnNetTick`, the
callbacks run at the end of every `recvfrom` on the game's socket by the thread that received the datagram (powerboost's
link and unlink sends and ecfx's tick register there), and `OnDroneKilled`, run on the libr15 thread that called
`recvfrom` (`src/quest/combat/dronekill.cpp` registers it). No document says what work may not run there:
`git grep -n -i 'network thread' -- docs AGENTS.md` finds only descriptive lines in ADR 0003.

**Hot paths.** ADR 0038 decision 1 makes "reconstruct, then hook" the default, and decision 3 allows a wrapper hook on a
hot path when its added time per frame is at most 10 µs (and every hook together at most 0.2 ms), and otherwise one of two
hot-path forms, a full replacement or a checked byte patch (`nevr_checked_patch`, `src/runtime/patch/checked_patch.h`).
AGENTS.md "Guardrails" ("Prefer a hook to a byte patch") names the same two forms. ADR 0046 rule 8 lets a moved combat
hook keep its form without a measurement, and ADR 0050 section 10 already calls a reconstructed body in place of a
per-frame original a full replacement under ADR 0038. Nothing says a hot path is reconstructed and never hooked.

**One implementation.** AGENTS.md "Project" says a feature is written once, with one hook per game function and a
per-binary address table, and that a Quest-only copy needs a stated platform reason in its commit. ADR 0039 builds on that
sentence; no ADR records it as a decision with its consequence. The tree holds both copies of the EchoCombat logic today:
`src/runtime/combat/` (`veilnet.cpp`, `powerboost.cpp`) and `src/quest/combat/` (`ec.cpp`, `powerboost.cpp`,
`dronekill.cpp` and the rest), and ADR 0046 rule 1 makes each combat behaviour a module in `src/quest/combat/`. The shared
combat core that replaces them is under `src/combat/` (`combat_host.h`, `combat_messages.h`, the component directories
such as `src/combat/drone/`), laid out by ADR 0050 section 10.

**Departures.** AGENTS.md rule 6 of "How an agent works here" forbids stopping the work to hand back a decision, and
"Decide two-way doors" has the seat decide a reversible choice and report it. "Documentation, plans and findings" marks a
known-wrong state at its site with `KNOWN-WRONG #<issue>`. No document says what a seat does when a rule cannot be met in
a piece of work: `git grep -n -i 'debt' -- docs AGENTS.md .claude` finds the Hard-Stops row "TODO/FIXME without owner
or ticket" ("Deferred tech debt") of the C++ addendum and the standards-audit skill's "debt list" in its description,
neither of which says how a departure is recorded.

## Decision

1. **No hook on the game's socket send or receive, and no communication outside the game.** No detour, GOT, JUMP_SLOT or
   import hook on `sendto`, `recvfrom` or their siblings (send, recv, sendmsg, recvmsg, WSASendTo, WSARecvFrom, WSASend,
   WSARecv), on PC or Quest, and no saved pointer to the real function taken for such a hook. No message between game
   peers (a server and its clients, or two clients) travels outside the game's protocol: no datagram of our own on the
   game's socket or on a socket of our own, no side channel, and no reading of another module's log text as a message.
   A control message between a server and its clients is a game message: it travels on the game's own broadcaster under
   its symbol id, through the plugin ABI's broadcast surface or the host's typed messages, as every other message does,
   and ADR 0050 fixes those messages for combat. Reason: a socket hook sits on every packet of the game and is invisible
   to the game's own protocol, and a private channel cannot be versioned, rate bounded or refused the way a broadcaster
   message is (an unknown type is refused as `unknown_type`, a sender past its bound is dropped and counted, ADR 0050
   sections 7 and 8). Code ported from another project gets no exemption (ADR 0034 rule 4 is the same rule for hooks).
   The game's service connections (the WebSocket bridge, ServerDB, the CDN) are not messages between game peers and are
   outside this rule.
2. **No loading on the network thread.** Work that loads resources, files or levels (a file open or read, a resource or
   level load, a library load, a fetch) is not done on a thread that runs the game's network I/O, nor in a handler that
   runs on it. Reason: a load on that thread stalls every packet behind it, which shows as time-outs, desyncs and dropped
   sessions. The network thread only moves messages and hands the work to the thread that owns it (the game's frame, or a
   worker of the component that does the load).
3. **A hot path is reconstructed, never hooked or byte-patched.** A game function is hot when ADR 0038 decision 2's
   measurement records at least one call per frame in its window (calls in the window divided by frames in the window,
   1 or more); a function ADR 0038 does not measure (one whose call rate is plainly per event) is not hot. A hot function
   is rebuilt as our own source with tests and installed as the function's one full replacement
   (ADR 0038 decision 3's first form, with ADR 0039's single owner). No wrapper hook and no code cave or byte patch is put
   on it. Reason: a hook on a hot path costs every frame and leaves the game's code patched; a reconstruction puts the
   behaviour in our source, where it is reviewed and tested.
   - This amends ADR 0038 decision 3 and supersedes, for a function this rule calls hot, two of its parts: the wrapper
     hook allowed at or under 10 µs of added time per frame, and the checked byte patch as a hot-path form. It also
     supersedes ADR 0038 decision 1's default ("reconstruct, then hook") for such a function.
   - What remains of ADR 0038: decision 2's measurement, which is the only test of hot and not hot; decision 4, the
     recorded and repeated measurement of a full replacement, held to decision 3's thresholds (a full replacement whose
     recorded added time is over them has no other allowed form: it ships as a rule 5 debt row that names the
     measurement and is ended by a cheaper reconstruction); and, for a function that is not hot, decisions 1 to 3 as
     written, so a non-hot site keeps "reconstruct, then hook" and may still take a checked byte patch where ADR 0038
     allows one.
4. **One implementation for PC and Quest.** A feature, or a port of another project's feature, is defined once, in shared
   code built for both binaries. Only the per-build address tables and the hook binding (the platform edge that installs
   the hook and adapts the game function's real shape) differ per platform. A Quest-only or PC-only copy of logic needs a
   stated platform reason in its commit message, and "it's Quest" is not one. Reason: two copies of one logic drift apart,
   and every fix has to be made twice.
   - Consequence for the EchoCombat copies: the logic of a behaviour that both `src/runtime/combat/` and
     `src/quest/combat/` implement moves into the shared combat core under `src/combat/` (ADR 0050 section 10), and
     each copy is deleted once that shared module and both its bindings, PC and Quest, have landed.
   - This amends ADR 0046 rule 1 for a combat behaviour the PC also has: its module in `src/quest/combat/` holds only
     the Quest hook binding (the install against the sentinel's hook manager), not a second implementation of its
     logic, and the component's Quest edge stays where ADR 0050 section 10 puts it, in `src/combat/`. A Quest-only
     behaviour with no PC twin keeps its logic in `src/quest/combat/` under ADR 0046 rule 1 as written, with the stated
     platform reason this rule asks for (`src/quest/combat/heaps.h`, which acts before android_main reads the heap
     sizes; `src/quest/combat/texture_quest2.h`; `src/quest/combat/refresh_rate.h`, the headset refresh-rate rule of
     ADR 0046 rule 3).
5. **Nothing blocks; a departure is written debt.** A rule that cannot be met in a piece of work does not stop the work.
   The departure is written down in the same turn as a debt row with five fields: the debt, the rule departed from, why,
   the owner, and what ends it. The row goes in a `## Decisions` section of the commit message that carries the departure,
   and in the release's debt ledger. Reason: a gate stops the work and hides the cost behind it; a written debt row keeps
   the work moving and makes the cost owned and visible, with what ends it.
   - This adds the debt record to rule 6 of "How an agent works here" (do the next documented step, never hand the
     decision back) and to "Decide two-way doors". It does not let a seat skip a rule silently: a departure with no row is
     a violation of the rule departed from, and of this one. A departure that leaves a known-wrong state in the tree is
     also marked at its site with `KNOWN-WRONG #<issue>` ("Documentation, plans and findings").
   - Every rule is such a rule, the Hard Stops of the C++ addendum included: a departure from one is a debt row like
     any other. A step AGENTS.md reserves for the owner (a deploy, a tag, a release) is not a departure: rule 6 already
     has the work go on and the step reported as not done.

## Finding a violation

Scope: `src/runtime`, `src/quest` (its plugins included), `src/combat`, `src/modules`, `src/core` and `sdk`, other than
tests, for S1 to S4; the commit messages of the work, for S3, S4 and S5.

- **S1.** A hook whose target is a socket send or receive function (search terms: `sendto`, `recvfrom`, `WSASendTo`,
  `WSARecvFrom`, `Real_sendto`, `Real_recvfrom`, `kSendtoSymbol`, `kRecvfromSymbol`, with `DetourAttach`, `MH_CreateHook`,
  `InstallThunk` or a JUMP_SLOT pin), or a saved pointer to the real one; a datagram our code builds and sends between
  game peers (search terms: `Packet` in `src/runtime/patch/ec_rules.h` and its users); or a hook that reads another
  module's log text and acts on its content (search terms: `WriteLogV`, `HookSelectionLogs`).
- **S2.** A load (a file open or read, `LoadLibrary`, `dlopen`, a resource or level load, an HTTP fetch) reached from a
  handler that runs on the thread of the game's network I/O: a socket hook's handler (S1's hits), a callback registered
  with `OnNetTick` or `OnDroneKilled` in `src/quest/combat/ec.h`, any other handler a change shows to run on that
  thread, or a function any of them calls.
- **S3.** A wrapper hook or a byte patch (`nevr_checked_patch`, a word patch, a code cave) on a function whose recorded ADR
  0038 measurement is at least one call per frame, added from this ADR on; or such a function replaced with no test of
  the reconstructed body.
- **S4.** Two implementations of one logic, one under `src/runtime` and one under `src/quest`, where neither is a
  per-build address table or a hook binding, added from this ADR on in a commit whose message states no platform reason,
  or states only that the code is for one platform.
- **S5.** A commit that departs from a rule (a known-wrong state it adds, a rule's check it leaves failing, a rule's step
  it leaves undone) with no debt row in its `## Decisions` section, or a row that lacks one of the five fields.

## Consequences

- The standards audit's two rulings (`ruling:no-socket-hooks`, `ruling:no-outside-channel`) can move to kind `adr` under
  S1 once this ADR is accepted, with a bump of the catalog's version (#2817 step 3).
- EchoCombat's socket hooks and its datagram network on both platforms are violations of rule 1 until ADR 0050's messages
  replace them; each is a debt row under rule 5 until then.
- A hot-path change no longer chooses between a wrapper, a replacement and a patch: it is a reconstruction with tests,
  and ADR 0038's measurement decides only whether the function is hot.
- The copies in `src/runtime/combat/` and `src/quest/combat/` of a behaviour both platforms have end with the landing
  of the shared module and both bindings for that behaviour.
- Two AGENTS.md texts change when this ADR is accepted (#2817 step 2), so the two do not disagree: the "Guardrails"
  bullet "Prefer a hook to a byte patch", which offers a checked byte patch as a per-frame exception (rule 3), and the
  C++ addendum's "This IS" line that says the "Code Review Hard Stops" table is enforced, which rule 5 makes a
  departure written as debt.
- A commit that departs from a rule carries a `## Decisions` section; the commit-evidence check does not require it.

## Not claimed

- That a hook in the tree today runs on a hot path, or what any measured cost is: no ADR 0038 measurement has been run
  for this record.
- Which thread runs the game's network I/O on PC: `Hooked_recvfrom` in `src/runtime/combat/veilnet.cpp` calls its thread
  the game's thread, and this record did not check that against the disassembly. Rule 2 binds whichever thread it is.
- That any work run from the receive hooks today loads a resource, a file or a level: the callbacks were named, not read
  for loads.
- Which thread runs the broadcaster's listener callbacks, rule 1's carrier, on either platform: not established. If
  it is the network thread, rule 2 binds those handlers too.
- That a check enforces any of the five rules: S1 to S5 are written so one can, and none exists for S2 to S5.
- The form of the release's debt ledger, and how an agent without access to it writes its row there: the commit's
  `## Decisions` section is the row's record in this repository.
