# Combat host, the combat core's port

Files: `src/combat/combat_host.h` (the port), `src/combat/tests/combat_host_fake.h` (the fake edge), `src/combat/tests/combat_host_test.cpp` and
`src/combat/tests/combat_host_test.cmake` (its test, target `test_combat_host`), `src/combat/CMakeLists.txt` (picks up the test fragments).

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

Every call answers a value and none can throw: the concept requires each member to be `noexcept`, so an edge whose member can throw does not satisfy it. The fake's recording members allocate; an allocation failure inside a `noexcept` member terminates, which a test fake accepts. A `HostStatus` has the number of the plugin ABI's `NevrBroadcastStatus` for the same
word (`sdk/include/nevr/broadcast.h` and `sdk/include/nevr/plugin_interface.h`), so the PC edge converts by value; the test ties each pair. The core
includes no platform header and no runtime header: it builds for PC now, and the Quest build adds `src/combat` through its own CMake when the Quest
edge exists.

## Edges

- **The fake**, `nevr_combat::FakeHost`: records every send and log record, answers the status, authority peer and clock a test sets, and delivers a
  message to the listener registered for its type (`Deliver`), or reports `kNoHandler`. Every rule is proven on it first.
- **The PC edge** binds the port to `nevr_peer_message::SendTyped`, `AuthorityPeer` and `Dispatch` (`src/runtime/compat/peer_message.h`,
  `peer_dispatch_rules.h`) and to the plugin ABI's three calls; it is a later seam and is not in the tree.
- Each edge carries `static_assert(nevr_combat::CombatHost<ThatEdge>)`.

## Records

The core writes no log line. It states a record through `Log`, and the edge writes it under `[NEVR.COMBAT]` with the run's header (the tag, the
role, the peer): the records of each combat component are listed in that component's own doc in this directory, and this port has none of its own.

## Where a combat test goes

The layout of the combat directories, their tests and their test-map files is decided once, in `docs/adr/0050-combat-message-schema.md` section 10.
Under that layout a test is a fragment `<stem>_test.cmake` that defines its target and appends its name to `NEVR_COMBAT_TESTS`;
`src/combat/CMakeLists.txt` includes every fragment it finds under `src/combat/tests/` and `src/combat/<component>/tests/`, and writes the names to
`combat_tests.list` in the build directory, which the whole run of `just test-auth-unit` reads. A named run (`just test-auth-unit <target>`) needs
no list. A new combat test therefore edits neither the justfile nor a CMakeLists.txt.
