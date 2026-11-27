<!-- moved from ADR 0016, lines 31-45 (Q3): Conformance and runaway-code table across six VM builds; evidence -->
## Measurements

Conformance under wine, at the 19-test contract the three prototypes ran. The runaway tests are `t5_*`;
`--pattern-dos` runs one `string.find` that backtracks for seconds inside a single C call; `--gc-dos` registers
a `__gc` that loops forever.

| | Lua 5.4.9 | Lua 5.5.1 | LuaJIT, JIT on | LuaJIT, JIT off | LuaJIT, `LUAJIT_ENABLE_CHECKHOOK` | Luau 0.742 |
| --- | --- | --- | --- | --- | --- | --- |
| conformance (19) | 19 | 19 | 15: all four `t5_*` hang | 19 | 19 | 19 |
| `--pattern-dos` | not stopped after 20 s | not stopped after 20 s | not stopped | not stopped | not stopped | stopped, 14.1 ms |
| `--gc-dos` | `__gc` refused by the binding | `__gc` refused | `__gc` unreachable (userdata only) | same | same | no script finalizers exist |
| arm64 OOM raised in compiled code | n/a | n/a | process exits (panic) | n/a | not run | n/a |

- LuaJIT's count hook does not run in JIT-compiled code; `LUAJIT_ENABLE_CHECKHOOK` makes it run, at about 67x
  the time of a JIT-on hot loop (2739 ms against 40.6 ms for 20M iterations, mingw).

<!-- moved from ADR 0016, lines 51-68 (Q3): Per-call cost and binary size tables with method; evidence -->
Per-call cost, mingw Release under wine, all six built and run in one slot, three interleaved rounds, median
of the three medians (`conformance_test --bench`: 10^6 calls of hook point `test.add`, median of five runs):

| ns per call | Lua 5.4.9 | Lua 5.5.1 | LuaJIT on | LuaJIT off | LuaJIT checkhook | Luau |
| --- | --- | --- | --- | --- | --- | --- |
| no callback | 27.2 | 27.7 | 27.3 | 26.7 | 26.9 | 25.5 |
| native C callback, get + set | 50.9 | 49.4 | 51.7 | 49.3 | 52.1 | 49.3 |
| empty script callback | 251.9 | 255.3 | 180.4 | 166.9 | 310.2 | 206.6 |
| script callback, `h:set('a', h:get('a') + 1)` | 473.2 | 455.9 | 264.0 | 252.2 | 568.1 | 313.0 |
| one script's state after the sample (bytes) | 19,629 | 20,148 | 33,183 | 33,183 | 33,183 | 369,096 |

Size added to the stripped conformance executable over the same executable with no VM (`-DNEVR_SCRIPT_VM=null`):

| | Lua 5.4.9 | Lua 5.5.1 | LuaJIT | Luau |
| --- | --- | --- | --- | --- |
| Windows x64 | +243,200 | +255,488 | +549,376 | +1,099,776 |
| Android arm64 | +322,720 | +338,176 | +626,512 | +901,760 |
