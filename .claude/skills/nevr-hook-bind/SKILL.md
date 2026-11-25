---
name: nevr-hook-bind
description: Use when a seam installs a hook on a game function on PC (an observer, a wrapper, or the binding of a reconstruction or a combat rule). Pins the target, checks its bytes before anything is written, installs through the one hook manager, logs the result to Rule 6, and tests both the match and the mismatch on a fake image.
---

# Binding a hook

A hook binds a decision to the game. On PC every hook goes through the process's one hook manager (ADR 0034,
`docs/adr/0034-one-hook-manager-per-process.md`): `PatchDetour` in `src/runtime/hook/patching.h`, which installs with
MinHook, records the target with HookGuard (`src/runtime/hook/hook_guard.h`) so a later overwrite is caught, and logs
a failed install at Warning itself. Never call MinHook, `DetourAttach` or a byte write directly.

## 1. Decide that a hook is the right tool

- **One owner** (ADR 0039, `docs/adr/0039-one-owner-per-game-behaviour.md`): before writing, grep the tree for the VA
  and the function's name (`git grep -n -i '<va without 0x>\|<name>' -- src`). If anything already hooks that
  address or decides that behaviour, the seam extends that owner or stops and reports; it never adds a second hook.
- **Hot path** (ADR 0051 rule 3; the measurement is ADR 0038, `docs/adr/0038-hot-path-rule.md`): find how often the
  function runs (its callers, whether it is in a per-frame update). A function the measurement records at one or more
  calls per frame is hot: it is rebuilt as our own source with tests and installed as its one full replacement, and no
  wrapper hook, code cave or byte patch goes on it (`docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md`,
  rule 3). A builder cannot measure (unit tests only): if the seam names no measured numbers for a function that may be
  hot, stop and report it.
- **Observe, do not patch**: prefer a wrapper that calls the original and acts on its result to one that skips it. On a
  function that is not hot, a byte patch is allowed where ADR 0038 allows one, written with the checked patch helper, never
  a blind write. On a hot function neither a wrapper nor a byte patch is installed (ADR 0051 rule 3).

## 2. Pin the target

In `<component>_targets.h` (naming.md "File roles": the pins hold addresses, never logic):

- the VA (`0x140000000` + RVA), with a comment naming where it was established (the address seam, or the existing
  pin it reuses);
- the prologue: at least the bytes MinHook overwrites, as a `std::array<std::uint8_t, N>` read from the PE file;
- a `static_assert` tying any offset the hook reads to the word it reads.

## 3. Check, then install

The model is `src/runtime/patch/new_unlocks_clear.cpp` (its `Matches` function, then the aggregate line):

1. Resolve with `ResolveVA_Checked` and compare with `ValidatePrologue` (`sdk/include/nevr/pc/nevr_common.h`). On a
   mismatch write nothing.
2. A mismatch is one Warning with the Rule 6 fields: the hook's `name`, `va`, `expected`, `actual`, and the first
   differing byte (`first_difference`), plus the consequence in words (what the player loses).
3. On a match, `PatchDetour(&original, &Detour, "<name>")`. Its return is read: a FALSE is not followed by an
   "installed" line.
4. One aggregate Info line per component at install: `<n> of <m> installed` (Warning when n < m).
5. A hook that can be removed is removed with `PatchRetire`, and its status read and logged.

## 4. The detour body

- Call the original through the trampoline pointer `PatchDetour` filled, with the original's exact signature and
  calling convention (`__fastcall` on x64 is the default; copy the reconstruction's signature).
- Do the work of the rule through the rule header; the detour reads game memory and calls the rule, nothing more.
- Nothing throws out of a detour: the game's frames above it cannot unwind C++ exceptions. Catch named types at the
  detour's edge and log them.
- No locks held across the call to the original; no allocation in a per-frame detour; no `Sleep`.
- Per-call lines are Debug, or bounded (Rule 13); the install lines above are the Info ones.

## 5. The test

On a fake image, as `src/runtime/tests/test_combat_bullet_spawn.cpp` does: a buffer holding the real prologue at its
real RVA, a fake module base, the real install function.

- **Match**: the hook installs, a call through the buffer reaches the detour, the detour calls the original, and the
  aggregate line says `1 of 1`.
- **Mismatch** (one byte of the prologue changed): nothing installs, the buffer is unchanged, and the Warning carries
  `expected=` and `actual=` with the exact hex (assert the strings, as `AChangedPrologueInstallsNothingAndSaysWhy`
  does).
- **Overlap**: a second install at the same VA is refused through HookGuard, if the component can meet another owner.
- **Rule off**: with the combat rule off, the detour's result equals the original's.

Mutants: drop the prologue check (the mismatch case goes red), drop the original call (the match case goes red),
invert the rule (the rule-off case goes red).

## Checklist

- [ ] VA and name grepped; no other owner (ADR 0039).
- [ ] Call frequency known; a hot function has ADR 0038 numbers in the seam, or the seam stops.
- [ ] VA, prologue and offsets in `<component>_targets.h`, read from the PE file, cited.
- [ ] `ResolveVA_Checked` + `ValidatePrologue` before any write; nothing written on a mismatch.
- [ ] Mismatch Warning has name, va, expected, actual, first_difference and the consequence.
- [ ] Install through `PatchDetour` only; its return read; aggregate `n of m installed` line.
- [ ] Detour calls the original with its exact signature; nothing escapes it; no lock, allocation or sleep per call.
- [ ] Fake-image test: match, mismatch, overlap (if it applies), rule off; each mutant red.
