# lobby_join: the dedicated server's lobby join path

What `CNSLobby::JoinRequestCBHost` and `CNSLobby::StartSessionCBHost` of echovr.exe decide, as the rules in
`src/runtime/server/lobby_join_rules.h`, their pins in `src/runtime/server/lobby_join_targets.h` and their tests in
`src/runtime/tests/lobby_join_rules_test.cpp`. Every address is echovr.exe (sha256
`b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043`, image base `0x140000000`), read in ReVault (project
`echovr`). The rules are a reading of the disassembly, unproven by any tool: no checker compares an x86-64 body with the
original. The names are ours.

## The two tables a join checks against

`StartSessionCBHost` builds two parallel arrays of N entries, N being the start message's player-limit byte:

| Array | Where | Entry | Count |
| --- | --- | --- | --- |
| player sessions (slots) | `lobby+0xC8` | 0x28 bytes: peer, 16-byte player session, join state, timeout | `lobby+0xD0` |
| entrant records | `lobby+0x360` | 0xD8 bytes: 16-byte player id, flags at +0x88, team at +0x8E | `lobby+0x368` |

Before the first start both counts are 0. A slot is free when its peer is `0xFFFFFFFFFFFFFFFF` (the global at `0x142025F38`).
The local peer is `0xFFFFFFFFFFFFFFFC` (`0x142025F20`).

## JoinRequestCBHost (`0x14060A920`, handler of SNSLobbyJoinRequestv4)

The argument is `{peer at +0, entries at +8, count at +0x10}` with 0x28-byte entries (player id at +0x00, player session at
+0x10, team word at +0x24). Branches in the order the code takes them:

| Step | Instructions | What it does | Result |
| --- | --- | --- | --- |
| Sender gate | `0x14060A940-0x14060A97C` | A request from the local peer skips it. Any other sender must be in the pending-connection set at `lobby+0x60`; the lookup (`0x140606F30`) erases the record. | not a candidate: reason 2 |
| No entries | `0x14060AA3A-0x14060AA67` | count 0 | reason 1, the service is not told |
| Duplicates | `0x14060AA6C-0x14060AB15` | each entry against the record of each slot index (`ComparePlayerEntries`, `0x14015D780`: same platform symbol and same account), whatever the slot's state; a match calls `RemoveEntrant(slot, 3)` (`0x140610700`), which ends by resetting the slot to free | slot freed |
| Lock gate | `0x14060AB5E-0x14060AB6B` | hostingFlags (`lobby+0x1C`) bit 3 set and `lobby+0x1EC` not 0 | R15D = 1, no slots: reason 4 |
| Slot chooser | `0x14060AB80-0x14060AB99` | a callback at `lobby+0x58`, when set, chooses the slots | not modelled |
| Team pre-check | `0x14060ABB0-0x14060ACF4` | only when hostingFlags bit 0 is clear and `numteams` is not 0: records are counted by team word; an entry whose team holds `players_per_team` ends the call | no reply at all |
| Slot scan | `0x14060AD16-0x14060AD70` | lowest free index below the record count, until every entry has one | granted slots |
| Mismatch | `0x14060AD76-0x14060AE3F` | granted count differs from the request's: log, refuse each entry to the service (bit 0 clear, service present), send `SNSLobbyJoinRejectedInternal` with reason `(R15D == 0) + 4`, disconnect | reason 5, or 4 when locked |
| Grant | `0x14060AE44-0x14060AEE5` | slot: peer, player session, state 1; record: player id, team | granted |
| Accept | `0x14060AF03-0x14060AFDD` | hostingFlags bit 0 clear: the service accepts the player sessions; set: the local accept (`CommitPlaceholder`, `0x140614350`) | accepted |

The reject payload is 0x14 bytes: the lobby session id (`lobby+0x1CC`), the reason byte, three zero bytes
(`0x14060ADE6-0x14060AE05`). The reject exit always follows with `Disconnect` on the same peer.

R15D is 0 on every path except the lock gate (`0x14060AB7A`, `0x14060AB7D`; nothing writes `[RBP+0x48]` before its reads at
`0x14060ACF0` and `0x14060AD72`), so an empty table, too few free slots and a slot chooser that grants fewer all send reason 5.

## StartSessionCBHost (`0x140616AE0`, handler of SNSLobbyStartSessionv4)

The argument has the session id at +0x08, a second 16-byte id at +0x18, the player-limit byte at +0x28, a flag byte at +0x29,
the settings JSON at +0x30/+0x38 and the entries at +0x40/+0x48 (0x28 bytes: player session at +0x00, player id at +0x10, team at
+0x24).

| Step | Instructions | What it does |
| --- | --- | --- |
| Slot table | `0x140616B0B-0x140616C18` | N = the limit byte. The old table is freed only when `lobby+0xD0` is not 0, with no `RemoveEntrant`. `lobby+0xD0` = N; N slots, each peer none, the unset GUID (`0x142100B20`), state 0, timeout 60.0f. N of 0 leaves `lobby+0xC8` at 0. |
| Session fields | `0x140616C1F-0x140616C58` | `lobby+0x1CC` and `lobby+0x1DC` from the message; `lobby+0x1EC` = 0 (unlocked); owner slot -1; `lobby+0x1FF` = the flag byte |
| Resets | `0x140616C5E-0x140616D16` | the container at `lobby+0x200`, `ClearSessionState`, `lobby+0x2A0`, two JSON objects |
| Record table | `0x140616D25-0x140616D87` | the old records destructed; `lobby+0x368` = the limit byte again; N records |
| Settings | `0x140616D8E-0x140616DCB` | the JSON is decoded; failure calls `EndSession` and returns, with the tables already replaced |
| Bot rows | `0x140616E0A-0x14061707A` | an entry whose first byte has low nibble 6 takes the next slot (local peer, its player session, state 2) and record; **no bound against N** |
| Local accept | `0x14061708C-0x1406170B9` | hostingFlags bit 0 is set while `CommitPlaceholder` takes the bots' player sessions, then put back |
| Announce | `0x1406170C2-0x1406171A2` | logs "start session", raises the local event `SNSLobbySessionStarting` |

## The early join

A join request dispatched before the start finds both counts at 0: the slot scan grants nothing, the mismatch exit sends
reason 5 and disconnects, and the sender's pending-connection record is already erased. That is the "Server is full" a client
sees when its join reaches the host before the session start. `lobby+0xD0` and `lobby+0x368` are both set from the same byte by the
start, so either tests "the start was applied"; a start whose limit byte is 0 leaves both 0, and a start whose settings do not
decode ends the session after both were replaced.

## Not modelled

The slot chooser; the parts of `RemoveEntrant` beyond its slot reset (its service notification, per-state messages, record
reset, owner reassignment, peer removal); a bot's display names and attribute set; the settings the start message carries;
`EndSession`. Behaviour no run has shown: the silent drop of the team pre-check, the bot overrun and the decode-failure order are
read from the disassembly only.
