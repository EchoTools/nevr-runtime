---
# atwd read contract
read: whole
read_via: cat docs/adr/0016-luau-for-scripting.md
audience: all
areas: [scripting]
summary: Luau, interpreter only, with upstream's sandbox and one sandbox thread per script, is the prototype's scripting VM.
---

# ADR 0016: Luau is the scripting VM

Status: accepted for the prototype (#440). The binding is `src/scripting/vm/luau/`, pinned to Luau `0.742`.

## Context

Mods are mostly one-file scripts that change a value or add a callback on a hook point (#440). They come from other people and run inside the game client and the game server on Windows x64 (mingw-w64) and on Quest (Android arm64). A script must reach only what the host API exposes (`src/extension/host_api.h`), and a script that errs, loops or allocates without end must never crash or hang the game.

Moved: `docs/audits/2026-11-27-script-vm-comparison.md`.

A count hook does not run inside a C function (Lua manual §4.7, `lua_sethook`), which is why `string.find` is unbounded on Lua and LuaJIT. Luau's matcher calls the interrupt (`VM/src/lstrlib.cpp:437-444` at `0.742`).

Not measured: any timing on a real arm64 CPU (qemu timings are functional only), any run on native Windows.

## Decision

Luau, interpreter only (no CodeGen), upstream's `luaL_sandbox`, one shared `lua_State` for the VM with a `luaL_sandboxthread` and a memory category per script (`NEVR_LUAU_SHARED_STATE`, default ON; OFF builds one `lua_State` per script, 61d18eb2c). (Evidence: `docs/audits/2026-11-27-script-vm-comparison.md`.)

1. **Runaway code is stopped everywhere the game can be held.** Luau is the only one of Lua 5.4/5.5, LuaJIT 2.1 and Luau that stops a script stuck inside one C call (`--pattern-dos`: stopped in 14.1 ms; the others not stopped after 20 s). On Lua and LuaJIT one `string.find` holds the game thread until it finishes; closing that would mean carrying patches to their string libraries. With LuaJIT's JIT on, the count hook does not run in compiled code and all four runaway tests (`t5_*`) hang.

2. **The sandbox is upstream's, not ours.** Luau states its sandbox cannot be escaped except through host functions and treats memory-safety bugs as vulnerabilities (`SECURITY.md` at `0.742`). With Lua and LuaJIT the sandbox is built by removal; LuaJIT's `getfenv` was a full mod-sandbox escape in Luanti (CVE-2026-40959, CVE-2026-41196), and LuaJIT's FAQ advises sandboxing at the process level.

3. **Per call it is faster than PUC Lua** (313 against 473 ns for `h:set('a', h:get('a') + 1)`, mingw Release under wine, median of three medians). LuaJIT is faster only in builds that either hang on a runaway loop (JIT on) or give up the JIT (off); with `LUAJIT_ENABLE_CHECKHOOK`, which stops runaways, it is the slowest (568 ns; about 67x a JIT-on hot loop: 2739 ms against 40.6 ms for 20M iterations).

4. **Author tooling is native.** Luau has a gradual type checker and `luau-lsp` takes definition files, so the typed API stubs are checked, not just hinted.

## Consequences

- About +1.1 MB on Windows (+1,099,776) and +0.9 MB on Quest (+901,760).

- **The shared state is the default.** One state holds every script, each in its own `luaL_sandboxthread` with its own memory category (`lua_setmemcat`). 20 scripts take 383,408 allocator bytes, against 7,340,960 with one state per script (about 367 KB each). The cost is about 20 ns more per callback in one wine run (281 against 260 ns for get + set). One state per script remains a build-time option for debugging.

- The script surface has no `debug` library (introspection reached host internals; errors already carry chunk:line), `os` only has `clock`, `date` and `time`, and no NaN or infinity reaches a FLOAT game value.

- Errors inside the VM are `longjmp` (`LUA_USE_LONGJMP=1`), so the VM and the binding build with `-fno-exceptions`; the binding keeps no object with a destructor alive across a call that can raise. Luau's parser and compiler throw and catch internally and build with exceptions; on Quest, compiling a script on the device needs those two libraries built with `-fexceptions`.

- The instruction budget counts Luau interrupt safepoints (loop back-edges, calls, returns), not VM instructions.

- Mod authors write Luau, a superset of Lua 5.1.

- Luau releases about weekly; the pin moves by deliberate update, with the conformance suite (`src/scripting/tests/conformance_test.cpp`) as the gate.
