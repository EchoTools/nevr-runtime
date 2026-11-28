---
# atwd read contract
read: whole
read_via: cat docs/adr/0004-quest-verification-regime.md
audience: all
areas: [quest-hooks, quest-auth-login]
summary: Mostly unbuilt; lifecycle, redirect-vector and source-parity tests run offline; no fixture, callback or Bionic tests.
---

# ADR 0004: Quest networking is verified against the exact binaries, offline

Status: accepted, mostly not implemented. The shared redirect vectors, the source-parity check and the hook-lifecycle tests exist (`src/runtime/tests/test_hooking.cpp`, `src/quest/tests/got_hook_test.cpp`; `just verify` runs `just test-quest-hooks`); the fixture, callback and Bionic tests are tranches of #158. The design being verified is ADR 0003.

The Quest port relies on callback contracts defined by game binaries. A matching method name or passing mock does not establish that a Quest binary calls a callback with the declared ABI.

Pin the exact PCVR and Quest binaries, map each platform boundary to binary evidence, and test shared networking behavior with offline fixtures and bounded harnesses. Routine checks need no headset, APK install, full game launch, local Nakama, live service, `config.json` or controller input. The offline suite qualifies only behavior that source analysis and bounded binary harnesses establish; a behavior they cannot establish needs a separately approved qualification, and a passing offline suite does not claim it works on a headset.

Boundaries under test (table: `docs/reference/quest-verification-boundaries.md`): config lookup and URL redirect, HTTP URL connection (a Quest counterpart is not established), hook lifecycle, pure service mapping. Add backends, not lifecycles: `src/core/hook_lifecycle.h` owns publication ordering and rollback, MinHook and GOT (`src/quest/sentinel/got_hook.cpp`) are its backends; do not force the Windows backend onto Bionic. Extend the shared-source tests; never copy URL policy into a Quest-only implementation.

Moved: `docs/reference/quest-verification-boundaries.md`.

PCVR identity for comparison fixtures: `echovr.exe` SHA-256 `b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043`, `CJson::String` at VA `0x1405FE290`, `HttpConnect` at VA `0x1401F60C0`. Confirm the PCVR build before using these addresses.

Test sequence, step 0 (pin the binaries and the source set): record the exact PCVR executable and the Quest APK plus `libr15.so`, `libpnsrad.so`, `libpnsradmatchmaking.so` and loader or shim identities: SHA-256, ELF build ID, architecture, SONAME, load-bias model, dependencies, imports and relocations. Compare each ELF hash with the disassembly before interpreting an address. Commit only reviewed, non-secret fixtures under `tests/quest/fixtures/<build-id>/`; generated evidence and scratch go under the work root (`NEVR_RUNTIME_WORK_ROOT`, else the per-user cache root `$XDG_CACHE_HOME/nevr-runtime-work`, else `$HOME/.cache/nevr-runtime-work`). A hash or build-ID mismatch fails the fixture test before any callback assertion.

Record the portable source list used by both targets. A test fails if either target substitutes a Quest copy of URL policy, login transformation, EVR framing or session behavior; only platform adapters and narrow ABI or hook-backend code may differ.

Step 1 (map each PCVR boundary to its Quest counterpart): record each boundary (PCVR symbol and detour, Quest call chain, AArch64 ABI, ownership, thread and timing, mechanism) with a status and an evidence reference per cell; fields in `docs/reference/quest-boundary-record.md`. Unknown stays unknown and is never filled from PCVR's ABI or a demangled name.

Moved: `docs/reference/quest-boundary-record.md`.

No hook implementation is selected until the map identifies a boundary and its callback contract. The tests exercise the production lifecycle and rollback APIs; they never simulate success by restoring test memory themselves. Before separate backends are chosen, record which existing library operations serve both Windows/x86_64 and Android/AArch64 and which need different instruction relocation, memory protection, cache synchronization or loader handling.

Step 2, callback contract tests (the first executable tests): (1) compile-time signature checks; (2) fixture-to-declaration checks against the pinned call-site, relocation and prologue bytes, each register mapping tied to decoded caller and callee instructions, never to a second hand-entered signature; (3) production-callback harness through the declared Quest function-pointer type with synthetic objects and a recorded original-call stub; (4) lifecycle tests through the production install and remove interfaces; (5) frequency and thread checks, from binary evidence first. Assertions of each: `docs/reference/quest-callback-contract-tests.md`.

Moved: `docs/reference/quest-callback-contract-tests.md`.

(6) Exact-binary caller check when static evidence leaves ABI, ownership or invocation unresolved: a bounded harness executes the identified call path from the pinned Quest ELF under arm64 Bionic and observes the production callback and the original-call result. Calling the callback directly, or invoking a candidate through a guessed type, is insufficient. Fake platform imports and the behavior they prevent the harness from proving are recorded. If the path cannot run without a full game launch, the status stays unresolved and only that hook's promotion waits for approved qualification. These tests show that nEVR's callback conforms to the verified call contract and that the hook lifecycle behaves; they do not show that a whole game process reaches the hook.

Step 3, shared behavior tests: the production portable files (config precedence and URL rewriting, login profile transformation, EVR framing, connection state, auth-route selection and secret redaction) are tested directly in the PCVR and Android targets. Cases: `docs/reference/quest-shared-behavior-tests.md`.

Moved: `docs/reference/quest-shared-behavior-tests.md`.

The socket boundary uses an in-process scripted loopback WebSocket peer that returns fixed config, login and matchmaking replies. It does not imitate Nakama account validation or lobby allocation, and no local Nakama, database or production connection is started.

Step 4 (Android): cross compilation does not prove Bionic execution. A primitive that depends on Bionic behavior gets a narrow arm64 Bionic harness on an emulator or VM, which never installs the game APK or launches the game. An unexecuted Bionic assertion is reported as a blocker for that backend, not as a pass. Artifact and adapter TLS checks run in `just test-android` and `just test-quest-tls`.

Moved: `docs/reference/quest-verification-recipes.md`.

Recipes in `justfile`: none of the existing host recipes (`just verify`, `test-quest-router`, `test-quest-hooks`, `test-quest-hooks-pinned`, `test-quest-tls`, `test-android`) executes a Quest binary under Bionic, so none establishes callback compatibility by itself. Planned and not yet existing (assertions in `docs/reference/quest-verification-recipes.md`): `just test-quest-fixtures`, `test-quest-callbacks`, `test-shared-networking`, `test-quest-android`, and `just test-quest`, which runs all of them and fails closed if an identity or a backend-specific runtime assertion is missing.

Pass conditions and stop points:
1. Binary identity is pinned: every disassembly observation ties to the exact file hash and build ID, with explicit address conversions.
2. A hook site is justified: the PCVR boundary and its Quest counterpart are mapped with evidence. A candidate name alone does not pass; with no corresponding callback or safe mechanism, that hook stops and reports the missing evidence.
3. The ABI test passes: the declared type and behavior agree with the call-site evidence and the lifecycle rollback is tested. Unknown ownership, return contract, frequency or call thread blocks promotion.
4. Shared behavior stays shared: the portable files are identical across both targets and cross-target fixture tests catch drift.
5. Network rules pass offline, with unit fixtures and the scripted peer.
6. Artifact and platform checks pass: the Android output has the expected AArch64 shape, and any Bionic-only claim has a Bionic test result.
