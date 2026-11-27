<!-- moved from ADR 0017, lines 316-324 (Q3): MetricLog search hits, call site, relocation and prologue bytes; looked up when maintaining the hook -->
Measured:

- `disasm_search_code` for `MetricLog`, scope `searched all 1,041 binaries in project echovr`: 3 hits, all in `libr15.so`: `MetricLog` at `0x130cc50`, its thunk at `0x10057c0`, and `CR15NetJsonLog::WriteLog` at `0x136a304`, the only decompiled caller.
- `disasm_search_code` for `deep_linking`, same scope: 5 hits. `echovr.exe` `GetMetricsPanelName` (`0x140f4b4c0`) maps the panel hash `0x75705bbdb2a10bd7` to the name, and `libr15.so` `Enter` (`0x2428098`, `0x24288a4`) compares the same hash.
- Call sites in the store `libr15.so` (`aarch64-linux-gnu-objdump -d`): one `bl` to the MetricLog PLT stub `0xf057c0`, at pinned `0x126a4cc`, inside `WriteLog` (entered at pinned `0x126a304`). No `b` to the stub.
- Relocation (`readelf -rW`): one `R_AARCH64_JUMP_SLOT` names the symbol, at pinned slot `0x36da2c8`, with addend `0x120cc50`. `readelf -sW --dyn-syms` gives the symbol's value as `0x120cc50` (FUNC, GLOBAL, DEFAULT).
- Prologue: the first four instruction words at pinned `0x120cc50` are `a9bc63f9 a9015bf7 a90253f5 a9037bf3`, the `stp` pairs that save the callee-saved registers. The observer compares these 16 bytes before it writes anything.
- The store file's SHA-256 is the pin in the `test-quest-hooks-pinned` recipe.
