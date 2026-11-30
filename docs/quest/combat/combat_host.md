# Combat host, the combat core's port

Files: `src/combat/combat_host.h` (the port), `src/combat/tests/combat_host_fake.h` (the fake edge), `src/combat/tests/combat_host_test.cpp` and
`src/combat/tests/combat_host_test.cmake` (its test, target `test_combat_host`), `src/combat/combat_host_windows.h` and `src/combat/combat_host_windows.cpp` (the PC
edge, in the static library `nevr_combat`), `src/combat/tests/combat_host_windows_test.cpp` and `src/combat/tests/combat_host_windows_test.cmake` (its test, target
`test_combat_host_windows`), `src/combat/CMakeLists.txt` (defines `nevr_combat` and picks up the test fragments).

## What the port is

The combat core is one implementation for PC and Quest (`docs/adr/0046-combat-is-part-of-the-quest-runtime.md`). It is written against the C++
concept `nevr_combat::CombatHost`, which names the five calls an edge offers and nothing else:

| Call | Answers | Meaning |
| --- | --- | --- |
| `Send(peer, type, body)` | `HostStatus` | one typed message, reliably; nothing is sent unless the status is `kOk` |
| `Listen(type, handler, user)` | `HostStatus` | the handler for the messages of `type`; one handler per type (`kDuplicateType`), never a null one (`kBadArgument`) |
| `AuthorityPeer()` | `PeerResult` | the server's peer for a client; a server answers `kNotOffered` |
| `NowMs()` | `std::uint64_t` | a millisecond clock; a rule is handed its time, so a test sets the clock |
| `Log(record)` | `void` | a record the core states (level, event, fields) |

The port has no call for the peers of a server's match. A binding that answers them (ADR 0050 section 4, "S to others") takes them as an input
of its own, and the PC runtime supplies `nevr_peer_message::MatchPeers` (`src/runtime/compat/peer_message.h`): the peers of the lobby's accepted entrants,
the same list the host's listener admits a server's sender against, empty on a client and while no lobby exists (#2841). The item-use relay's
`Inputs::matchPeers` is that function (`src/runtime/combat/item_use_relay.h`).

Every call answers a value and none can throw: the concept requires each member to be `noexcept`, so an edge whose member can throw does not satisfy it. The fake's recording members allocate; an allocation failure inside a `noexcept` member terminates, which a test fake accepts. A `HostStatus` has the number of the plugin ABI's `NevrBroadcastStatus` for the same
word (`sdk/include/nevr/broadcast.h` and `sdk/include/nevr/plugin_interface.h`), so the PC edge converts by value; the test ties each pair. The core
includes no platform header and no runtime header: it builds for PC now, and the Quest build adds `src/combat` through its own CMake when the Quest
edge exists.

## Edges

- **The fake**, `nevr_combat::FakeHost`: records every send and log record, answers the status, authority peer and clock a test sets, and delivers a
  message to the listener registered for its type (`Deliver`), or reports `kNoHandler`. Every rule is proven on it first.
- **The PC edge**, `nevr_combat::WindowsHost` (`src/combat/combat_host_windows.h`; "The PC edge" below).
- Each edge carries `static_assert(nevr_combat::CombatHost<ThatEdge>)`.

## The PC edge

`nevr_combat::WindowsHost` binds the port to the host's typed-message half through the plugin ABI's three broadcast calls (`nevr::BroadcastListen`,
`BroadcastSend` and `BroadcastAuthorityPeer`, `sdk/include/nevr/broadcast.h`; `docs/reference/plugin-broadcast.md`), the way a plugin calls them, so the
library `nevr_combat` includes no runtime header and `nevr_runtime` links it. It calls `Log()` (`src/core/logging.h`) and does not link `nevr_core`: the final link supplies it
(`nevr_runtime` lists `nevr_combat` before `nevr_core`; the test defines `Log()` and reads the lines). It holds a copy of the `NevrGameContext` the host built (the part its
`ctx_size` covers) with `plugin_id` set to `combat`: the core is the one owner of every handler it registers, and `RemoveListeners("combat")` in
`src/runtime/ext/plugin_broadcast.h` drops them. A null context, or one that ends before the broadcast fields, answers `kNotOffered` for every call.
Nothing installs it in this tree: a cutover seam builds one `WindowsHost(&context, "server" or "client")`, gives the core a reference and calls `Tick()` once per
frame.

- **Statuses** convert by value (`HostStatus` and `NevrBroadcastStatus` are tied by `static_assert`s); a value the ABI does not name answers `kSendFailed`, so it is
  never retried.
- **Listen and its retry rule.** `Listen` forwards to the host. `kNotReady` (the broadcaster is not up) is answered to the core as it is, and the edge keeps the
  registration in a table of at most 15 slots, one for each combat message type (`kMaxListeners`): `Tick()` asks the host again for each pending slot, on every
  frame, until it answers something other than `kNotReady`. Any other answer, `kNotOffered` included, is final: the slot is freed and the host is never asked
  again. A type already in the table is `kDuplicateType` without asking the host, a zero type or a null handler is `kBadArgument`, and a sixteenth type is
  `kBadArgument`.
- **A received message** reaches the core's `Handler` with its sender, type and body through one static trampoline: the host's `user` pointer is the
  registration slot, which holds the core's handler and user pointer. No allocation per message and no global. A body over 1007 bytes (`nevr::kBroadcastMaxBody`),
  or a null body with a size, is refused and never reaches the core.
- **A send** over 1007 bytes is refused by the edge as `kBadArgument` and the host is not asked; any other body goes to the host.
- **`NowMs`** reads `GetTickCount64`, as the CDN's `WindowsEnv` does; a test hands the constructor a clock.
- **Frequency** (ADR 0038): `Tick()` runs once per frame once wired. With nothing pending and its record written it does four comparisons while nothing is registered (pending, nothing pending, announced, bound; three once announced): no host call, no
  allocation, no log. That is read from the code, not measured: "the frame cost of the combat edge's `Tick` when idle" is measured by the cutover that wires it.
- **Threads:** every call is made on the game thread; the class holds no lock. A `WindowsHost` outlives the host's listeners and is neither copied nor moved,
  because the host holds the address of each slot.

### Records

All are `[NEVR.COMBAT]` lines in the printf form (`[NEVR.COMBAT] <event> role=<server|client> <key>=<value> ...`; a value with a space, `=`, `"`, `\` or a control
character is quoted). The structured call of ADR 0027 is not built, so a record is one `Log()` line; the run's header is the logger's. No line carries a body.

| Level | Event and fields | When |
| --- | --- | --- |
| Info | `[NEVR.COMBAT] combat edge started role=<client\|server>; the combat core ticks each frame, and no combat listener is registered until a binding seam registers one from a frame` (written by the runtime's `src/runtime/combat/combat_edge.cpp`, not by the core) | once, on the first frame the runtime's dispatcher runs after the host's flags are known; the runtime's one edge exists from then on, and `nevr_combat_edge::Shutdown`, which `UnloadPlugins` calls first, drops its listeners and releases it (`UnloadPlugins` has no production caller). A production process never releases it: the runtime's owner is leaked, so no destructor runs at DLL detach on the `ExitProcess` path (one would take the dispatch table's mutex and the log's locks under the loader lock, which a thread ended inside a log call leaves held), and the `TerminateProcess` path (`PerformGracefulShutdown`, `ForceFatalExit`) runs none either; nothing is lost, because no listener is registered in this tree and none can fire after the process ends |
| Info | `combat broadcast bound listeners=<n>` | once, at the `Tick` after the last pending listen was bound (or at the first `Tick` when every listen was bound at once); again if a later registration is bound |
| Warning | `combat broadcast not bound kind=<name> type=0x<16 hex digits> status=<name> code=<n> suppressed=<n> consequence="..."` | once for each listen that ended final (`not_offered`, `bad_argument`, `reserved_type`, `duplicate_type` or another status the edge does not retry); `code` is the host's own answer, so a status the ABI does not name keeps its number; a listen has no peer and no body, so the line carries neither; at most 10 in 10 s, the rest counted in the next one's `suppressed` |
| Warning | `combat broadcast still pending listeners=<n> waited_ms=<n> consequence="..."` | once when a listen has answered `kNotReady` for 60 s (`kPendingWarnMs`); the edge keeps asking every frame, and a later wait is warned again |
| Info | `<kind> sent` and `<kind> received`, each with `kind=<name> peer=<n> bytes=<n> unlogged_before=<n>` | one per message the host took or the edge delivered (the event form of ADR 0050 section 8); at most 10 per (peer, kind) in 10 s whichever way the message goes, the lines past that counted in the next one's `unlogged_before` (no message is dropped for it); the limiter remembers 15 kinds x 32 peers (the host's `AcceptLimiter::kMaxPeers`) = 480 pairs and forgets the least recently used |
| Warning | `message refused kind=<name> peer=<n> bytes=<n> reason=<oversize\|undecodable> suppressed=<n>` | a send or a received message the edge refuses; at most 10 in 10 s, the rest counted in the next one's `suppressed` |

The runtime creates the process's one `WindowsHost` (`src/runtime/combat/combat_edge.h`, S58): `nevr_combat_edge::OnFrame` runs on the game-loop thread from the frame dispatcher (`src/runtime/frame/tick.cpp`), creates the edge on the first call and ticks it on every later call. The frequency of that dispatcher is read from the code: it runs at most once per 8 ms (`kTickIntervalUs`, `tick.cpp`), so the idle `Tick` runs about 125 times a second; the cost of that call is not measured in this tree, and the cutover that adds a binding must measure it before it adds work to `Tick`.

`kind` is the message's name without `nevr_combat_` (`veil`, `medigun_beam`, ...; the fifteen of `src/combat/combat_messages.h`), `unknown` for another type.
The core's own records (`Log(record)`) are written the same way, with its event and fields.

## Records (the core)

The core writes no log line. It states a record through `Log`, and the edge writes it under `[NEVR.COMBAT]` with the run's header (the tag, the
role, the peer): the records of each combat component are listed in that component's own doc in this directory, and this port has none of its own.

## Where a combat test goes

The layout of the combat directories, their tests and their test-map files is decided once, in `docs/adr/0050-combat-message-schema.md` section 10.
Under that layout a test is a fragment `<stem>_test.cmake` that defines its target and appends its name to `NEVR_COMBAT_TESTS`;
`src/combat/CMakeLists.txt` includes every fragment it finds under `src/combat/tests/` and `src/combat/<dir>/tests/`, and writes the names to
`combat_tests.list` in the build directory, which the whole run of `just test-auth-unit` reads. A named run (`just test-auth-unit <target>`) needs
no list. A new combat test therefore edits neither the justfile nor a CMakeLists.txt.
