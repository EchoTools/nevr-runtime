---
name: nevr-reconstruct
description: Use when a seam establishes a game function's PC address, imports a proven reconstruction into its component directory under src/combat, or writes one from the disassembly. Establishes the address from the PC binary itself, keeps the proof with the body, and tests the body's output on a fake object.
---

# Establishing and importing a reconstruction

A reconstruction is the game's own function rewritten as C++ from the disassembly, so that a hook can replace or
wrap it in readable code (AGENTS.md "Reverse engineering", "Prefer a hook to a byte patch"). Reconstructions are made
and kept in nevr-giveyouup. nevr-runtime keeps only the proven bodies its components use: each one lives in its
component's directory under `src/combat/<dir>/` and is compiled by that component's test (ADR 0050 section 10). Nothing
reconstructed lives anywhere else in nevr-runtime, and there is no reconstruction library. The rule this skill follows
still holds: a body is imported only once it is complete and proven, and **a PCVR address is included only when
independently established**.

Two kinds of seam use this skill. Never do both in one seam.

**Quest and PC are one source.** A reconstruction proven ACCEPT against the Quest build is the source for the PC build:
the game is one codebase compiled for two binaries (AGENTS.md "Project"). A seam here therefore does NOT re-prove that
the body "means the same on PC". It establishes the PC address and call shape (kind A), imports the proven body and
checks that it compiles clean under mingw `-Werror` (kind B), and carries the combat rule on top. The one exception is
code that touches the platform interface API (the platform-specific layer under the game): there the Quest proof does
not carry over, and the seam says so and proves it on PC.

**Only a proven file is evidence.** The reconstructions in nevr-giveyouup include copies made from older sources that were
never proved: apart from the bodies an import seam (kind B) has placed under `src/combat/<dir>/`, a file there is "the old,
unproven file", never evidence for a decision, a header comment or a test. A seam that points at one names
the nevr-giveyouup commit and the grade of the file it may use (ACCEPT; or a REVIEW file with the number of the
decision that allows it). A file with no such import is unproven. Where a folded header cites an unproven file as
evidence, the citation is re-checked against the proven body and updated, and any decision whose reading changes is fixed.

## A. Establish the PC address

The Quest proof gives a Quest VA. The PC function is the same function compiled differently (AGENTS.md "Project"),
but its address, its size, its inlining and its struct offsets are facts of `echovr.exe`, read from `echovr.exe`.

1. **Find the candidate.** Start from what is known: a caller or callee already named on PC, a string it uses, an RVA
   from the inventory (an RVA plus the image base 0x140000000 is the VA). In ReVault, read the function at that VA:
   its start, its size, its callers, its callees.
2. **Confirm the identity.** At least two independent matches with the Quest proof: the same callees in the same
   order, the same struct offsets read from the same arguments, the same constants or strings. A ReVault name that
   disagrees with the expected name (a reconstructed row named differently) is a finding: report it and stop; do not
   build on a disputed identity.
3. **Check for inlining.** A Quest function can be inlined on PC. If the PC candidate is much larger than the Quest
   body, or the expected call site calls nothing, say so: the seam then needs a split, not an address.
4. **Read the bytes.** The prologue comes from the PE file, not from memory or a log: convert the RVA to a file
   offset through the section table and read the first 16 bytes. Record them as they are.
5. **Record it.** In the component's `<component>_targets.h`: the VA, the size, the prologue array, the struct offsets
   the body uses, each with a comment naming the ReVault binary, the function and the instructions read. No literal
   appears twice; the offsets are named constants (AGENTS.md "No magic numbers", "Limit source").
6. **Test.** A unit test that ties the record to the reconstruction's own constants (the offsets the body uses equal
   the ones the targets header records) and fixes the prologue's length. The binding seam later pins the bytes.
7. **Search the whole game** before claiming a function has no other copy: a negative from `echovr.exe` alone is not a
   finding (AGENTS.md "Search the whole game, never one binary"). State "searched N of N binaries".

## B. Import a proven body

1. **The source.** A file from the reconstruction pipeline whose proof verdict is ACCEPT, at a named commit. A file
   whose verdict is REVIEW, or graded below what the seam asks for, is not imported; report it. The one exception is a
   REVIEW file that a named ruling of the loop's coordinator authorizes for that file (the paragraph before section A):
   the commit message then names the source commit, the grade with its numbers and the ruling.
2. **Copy it whole.** Byte for byte, with its header (Quest VA, ReVault binary and node, grade, proof line). Add one
   header line for the PC address only if seam A established it, citing that seam's targets header.
3. **The namespace keeps the game's spelling**: `NRadEngine::nevr_reconstruction` and the game's class names
   (naming.md "Names in the tree that are not models"; add the file to `RECONSTRUCTION_FILES` in `tools/naming_inventory.py`,
   which applies the rule to it).
4. **The prelude.** A body that includes the pipeline's prelude header needs it in the tree too, directly under
   `src/combat/` (`src/combat/pipeline_prelude.h`, ADR 0050 section 10), reached by the test's include path. Read it first:
   - A Ghidra `ulong` typedef as `unsigned long` is 64 bits on the Quest (LP64) and 32 bits on Windows x64 (LLP64).
     On mingw every use of it changes meaning. Replace it with `std::uint64_t` in the imported copy, and say so in the
     commit message with every line changed.
   - A `#define` constant breaks the tree's rule; make it a `constexpr` in the copy.
   - Any other change to the proven text is a finding, not an edit.
5. **Place it.** Copy the body to `src/combat/<dir>/<stem>.cpp` (the component's directory, named for its area), with its
   test beside the component's tests in `src/combat/<dir>/tests/`: the test's CMake fragment defines the test target,
   includes the body path-qualified from `src/`, and carries the body's compile options with a comment naming each
   one. One map row per file, in the directory's pair of map files (`tools/test_map/components/src~combat~<dir>.jsonl`,
   `src~combat~<dir>~tests.jsonl`), copied from a sibling. Not a library line: nothing else links the body.
6. **Replacing a tracked body** (a higher grade of a file the tree has): read `git log --follow` of the old file
   first, and carry every fix in its history into the commit message's "Siblings".

## C. Test the body's output

A reconstruction is tested by what it does, not by how it looks: lay a fake object out at the recorded offsets, call
the body, and assert what it wrote and which callbacks it made, in order. One case per branch the seam relies on.
The binding seam later shows the stock behaviour still runs when the combat rule is off.

## Hot functions

If the function is called per frame or from many sites (a dispatch function, an update), its hook is decided by ADR
0038's measurement, not by this seam. Record its callers and say whether a measurement is owed; never guess its
frequency.

## Checklist

- [ ] One kind only: A (address) or B (import).
- [ ] A: two independent matches with the Quest proof; ReVault name agrees or the disagreement is reported.
- [ ] A: inlining checked; prologue read from the PE file; VA, size, prologue and offsets in `<component>_targets.h`.
- [ ] A: binaries searched stated as "N of N".
- [ ] B: source is ACCEPT at a named commit (or a REVIEW file a named ruling authorizes: the message names the ruling); copied whole with its header.
- [ ] B: no "means the same on PC" check was added; the exception (the body touches the platform interface API) is named if it applies.
- [ ] B: `ulong` and `#define` in the prelude handled and every changed line listed.
- [ ] B: namespace keeps the game's spelling; body placed under `src/combat/<dir>/` with its test fragment and map rows; the header names the nevr-giveyouup commit and grade (or the test header does, if the body is kept byte for byte).
- [ ] C: output test on a fake object, one case per branch relied on; red without the body.
- [ ] Hot function: callers recorded; ADR 0038 measurement named as owed, not guessed.
