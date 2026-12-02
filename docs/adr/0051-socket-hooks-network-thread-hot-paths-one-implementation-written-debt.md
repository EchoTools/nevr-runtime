---
# atwd read contract
read: whole
read_via: cat docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md
audience: all
areas: [hook-rules, pc-combat, quest-combat, docs-process]
summary: Bans socket hooks, net-thread loads; hot paths rebuilt, one implementation; departures and EchoCombat's hooks are debt.
---

# ADR 0051: no socket hooks, no loading on the network thread, hot paths reconstructed, one implementation, departures written as debt

Status: accepted. Applies to the runtime, the Quest sentinel and its combat modules, the shared combat core under `src/combat/`, and every plugin, on PC and Quest. Builds on ADR 0034, 0039, 0046 and 0050. Amends ADR 0038 decision 3 and supersedes, for a hot function, its wrapper hook, its checked byte patch and decision 1's default (rule 3); amends ADR 0046 rule 1 (rule 4). Records AGENTS.md 'Project' (one implementation for PC and Quest) as a decision, and adds rule 5's written debt to rule 6 of 'How an agent works here' and to 'Decide two-way doors'.

## Decision
1. **No hook on the game's socket send or receive, and no communication outside the game.** No detour, GOT, JUMP_SLOT or import hook on `sendto`, `recvfrom` or siblings (send, recv, sendmsg, recvmsg, WSASendTo, WSARecvFrom, WSASend, WSARecv), on PC or Quest, and no saved pointer to the real function taken for such a hook. No message between game peers travels outside the game's protocol: no datagram of our own on the game's socket or a socket of our own, no side channel, no reading of another module's log text as a message. A control message between a server and its clients is a game message on the game's broadcaster under its symbol id, through the plugin ABI's broadcast surface or the host's typed messages; ADR 0050 fixes the combat ones. Reason: a socket hook sits on every packet and is invisible to the game's protocol; a private channel cannot be versioned, rate bounded or refused the way a broadcaster message is (`unknown_type`, dropped and counted past its bound, ADR 0050 sections 7 and 8). Ported code gets no exemption (ADR 0034 rule 4). The game's service connections (WebSocket bridge, ServerDB, CDN) are outside this rule.

2. **No loading on the network thread.** Work that loads resources, files or levels (file open or read, resource or level load, library load, fetch) is not done on a thread that runs the game's network I/O, nor in a handler that runs on it. Reason: a load there stalls every packet behind it (time-outs, desyncs, dropped sessions). The network thread only moves messages and hands work to the thread that owns it (the game's frame, or a worker of the component).

3. **A hot path is reconstructed, never hooked or byte-patched.** A function is hot when the ADR 0038 decision 2 measurement records at least 1 call per frame in its window (calls divided by frames); a function ADR 0038 does not measure (per-event call rate) is not hot. A hot function is rebuilt as our own source with tests and installed as its one full replacement (ADR 0038 decision 3's first form). ADR 0039 decision 5 governs the replacement's ownership and feature inputs. No wrapper hook, code cave or byte patch goes on it. Reason: a hook on a hot path costs every frame and leaves game code patched; a reconstruction is reviewed and tested source.

What remains of ADR 0038: decision 2's measurement, the only test of hot; decision 4's recorded and repeated measurement of a full replacement against decision 3's thresholds (a replacement over them has no other allowed form: it ships as a rule 5 debt row naming the measurement, ended by a cheaper reconstruction); and, for a function that is not hot, decisions 1 to 3 as written (reconstruct, then hook; a checked byte patch where ADR 0038 allows one).

4. **One implementation for PC and Quest.** A feature, or a port of another project's feature, is defined once, in shared code built for both binaries. Only the per-build address tables and the hook binding (the platform edge that installs the hook and adapts the game function's real shape) differ. A Quest-only or PC-only copy of logic needs a stated platform reason in its commit message; 'it's Quest' is not one. Reason: two copies drift apart and every fix is made twice.

- The logic of a behaviour that both `src/runtime/combat/` and `src/quest/combat/` implement moves into the shared combat core under `src/combat/`. Follow ADR 0039 decision 5 for ownership and ADR 0050 section 10 for combat paths. Each copy is deleted once the shared module and both bindings, PC and Quest, have landed.

- Amends ADR 0046 rule 1 for a combat behaviour the PC also has: its module in `src/quest/combat/` holds only the Quest hook binding (the install against the sentinel's hook manager), not a second implementation; the Quest edge stays where ADR 0050 section 10 puts it, in `src/combat/`. A Quest-only behaviour with no PC twin keeps its logic in `src/quest/combat/` under ADR 0046 rule 1, with a stated platform reason.

5. **Nothing blocks; a departure is written debt.** A rule that cannot be met in a piece of work does not stop the work. The departure is written in the same turn as a debt row with five fields: the debt, the rule departed from, why, the owner, what ends it. The row goes in a `## Decisions` section of the commit message that carries the departure, and in the release's debt ledger. Reason: a gate stops the work and hides the cost; a debt row keeps the work moving and makes the cost owned and visible.

- Adds the debt record to rule 6 of 'How an agent works here' (do the next documented step, never hand the decision back) and to 'Decide two-way doors'. A departure with no row violates the rule departed from and this one. A departure that leaves a known-wrong state in the tree is also marked at its site with `KNOWN-WRONG #<issue>`.

- Every rule is such a rule, the Hard Stops of the C++ addendum included: a departure is a debt row. A step AGENTS.md reserves for the owner (a deploy, a tag, a release) is not a departure: the work goes on and the step is reported as not done.

## Finding a violation
Scope: `src/runtime`, `src/quest` (plugins included), `src/combat`, `src/modules`, `src/core` and `sdk`, other than tests, for S1 to S4; the commit messages of the work, for S3, S4 and S5.

- **S1.** A hook on a socket send or receive function (terms: `sendto`, `recvfrom`, `WSASendTo`, `WSARecvFrom`, `Real_sendto`, `Real_recvfrom`, `kSendtoSymbol`, `kRecvfromSymbol`, with `DetourAttach`, `MH_CreateHook`, `InstallThunk` or a JUMP_SLOT pin) or a saved pointer to the real one; a datagram our code builds and sends between game peers (`Packet` in `src/runtime/patch/ec_rules.h` and its users); a hook that reads another module's log text and acts on it (`WriteLogV`, `HookSelectionLogs`).

- **S2.** A load (file open or read, `LoadLibrary`, `dlopen`, resource or level load, HTTP fetch) reached from a handler on the game's network I/O thread: a socket hook's handler (S1 hits), a callback registered with `OnNetTick` or `OnDroneKilled` in `src/quest/combat/ec.h`, any other handler shown to run on that thread, or a function any of them calls.

- **S3.** A wrapper hook or byte patch (`nevr_checked_patch`, word patch, code cave) on a function whose recorded ADR 0038 measurement is at least 1 call per frame, added from this ADR on; or such a function replaced with no test of the reconstructed body.

- **S4.** Two implementations of one logic, one under `src/runtime` and one under `src/quest`, neither a per-build address table nor a hook binding, added from this ADR on in a commit whose message states no platform reason or only that the code is for one platform.

- **S5.** A commit that departs from a rule (adds a known-wrong state, leaves a rule's check failing or step undone) with no debt row in its `## Decisions` section, or a row missing one of the five fields.

## Consequences
- The standards audit's rulings `ruling:no-socket-hooks` and `ruling:no-outside-channel` moved to kind `adr` under S1 when this ADR was accepted, with a bump of the catalog's version (#2817 step 3; `tools/cmd/standards-audit/catalog.go`).

- EchoCombat's socket hooks and datagram network on Quest violate rule 1 until ADR 0050's messages replace them; each is a debt row under rule 5 until then. At 8e9d87ed9 the Quest sites are four: the libc `sendto` and `recvfrom` installs and the `WriteLogV` hook (`src/quest/combat/ec.cpp`, `InstallOne<RecvThunk>`, `InstallOne<SendThunk>`, `LogHook("writelogv")`), and `SendPacket`, which sends our datagram on the game's socket. Each names this ADR beside it (commit "docs(combat): the Quest socket-hook sites name their ADR 0051 debt row"; a policy test holds the sites to it). The PC has no sendto or recvfrom symbol hook at 8e9d87ed9 (`src/runtime/combat/combat.cpp:255` logs `sendto_recvfrom_hooks_not_installed`). The PC server's broadcaster recvfrom wrapper hook (`src/runtime/patch/server_frame_wait.cpp:318`, installed for servers by `boot.cpp:957`) is a hook on the game's own function, not on libc. It is a rule 1 departure declared under rule 5: its debt row sits beside the hook (commit of this change), it is kept because the server's frame wait reads the receive path there, and it ends when ADR 0050's messages replace the datagram path, as the Quest sites do. The same server installs a hook on `CBroadcaster::SendRecvDrain` (`src/runtime/patch/server_frame_wait.cpp:322`, `BROADCASTER_SEND_RECV_DRAIN`), the game's once-a-frame UDP send and receive pump (`src/runtime/hook/addresses.h:141`), and the client's hook on `CBroadcaster::Send` (`src/runtime/patch/peer_timeout_log.cpp:86`, installed on clients only), which is the game's send path: a rule 1 departure declared under rule 5 in the same way: a rule 1 departure declared under rule 5 in the same way, with its debt row beside the hook. It is declared without a disassembly check that it reaches sendto or recvfrom itself; that check is not made here and the row stands either way.

- Two AGENTS.md texts changed when this ADR was accepted (#2817 step 2): the 'Guardrails' bullet 'Prefer a hook to a byte patch', which offered a checked byte patch as a per-frame exception (rule 3), and the C++ addendum's 'This IS' line saying the 'Code Review Hard Stops' table was enforced, which rule 5 makes a departure written as debt.

## Not claimed
- That a hook in the tree today runs on a hot path, or any measured cost: no ADR 0038 measurement has been run for this record.

- Not established: which thread runs the game's network I/O on PC (`Hooked_recvfrom` in `git show 9bf548e52^:src/runtime/combat/veilnet.cpp` calls it the game's thread; not checked against the disassembly; rule 2 binds whichever it is); whether any work run from the receive hooks loads a resource, file or level (callbacks named, not read for loads); which thread runs the broadcaster's listener callbacks on either platform (if the network thread, rule 2 binds those handlers too).

- That a check enforces rules 2 to 5: only S1 has one (`tools/cmd/standards-audit/catalog.go:56`); none exists for S2 to S5. The policy test `TestSocketHookSitesCarryTheirDebtRow` checks rule 5's debt row at the keyed call sites only: `src/quest/combat/ec.cpp` (the socket and WriteLogV installs and SendPacket), `src/runtime/patch/server_frame_wait.cpp` (the recvfrom and drain installs) and `src/runtime/patch/peer_timeout_log.cpp` (the client's CBroadcaster::Send hook). A socket hook added elsewhere, or under another call shape, is not checked.

- The form of the release's debt ledger, and how an agent without access to it writes its row there, is open; the commit's `## Decisions` section is the row's record in this repository.
